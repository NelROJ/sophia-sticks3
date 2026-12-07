#pragma once

#include <Arduino.h>
#include <atomic>
#include <M5Unified.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <Preferences.h>
#include <NimBLEDevice.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <IRrecv.h>
#include <IRutils.h>
#include "esp_wifi.h"
#include "pins_sticks3.h"

// Contadores atomicos para o monitor passivo de canal Wi-Fi (modo promiscuo)
static std::atomic<uint32_t> g_sniffTotal{0};
static std::atomic<uint32_t> g_sniffMgmt{0};
static std::atomic<uint32_t> g_sniffDeauth{0};

static void wifiPromiscuousCb(void* buf, wifi_promiscuous_pkt_type_t type) {
    g_sniffTotal.fetch_add(1, std::memory_order_relaxed);
    if (type == WIFI_PKT_MGMT && buf != nullptr) {
        g_sniffMgmt.fetch_add(1, std::memory_order_relaxed);
        const auto* pkt = static_cast<const wifi_promiscuous_pkt_t*>(buf);
        uint8_t frameCtrl = pkt->payload[0];
        // 0xC0 = Deauthentication, 0xA0 = Disassociation
        if (frameCtrl == 0xC0 || frameCtrl == 0xA0) {
            g_sniffDeauth.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

class HardwareTools {
private:
    IRsend irsend{StickS3Pins::IR_TX};
    IRrecv irrecv{StickS3Pins::IR_RX, 1024, 50, true};

    void ensureBleReady() {
        if (!NimBLEDevice::isInitialized()) {
            NimBLEDevice::init("Sophia-StickS3");
        }
    }

public:
    void begin() {
        irsend.begin();
    }

    // 1) Telemetria do dispositivo
    String getDeviceStatus() {
        int bat = M5.Power.getBatteryLevel();
        int rssi = WiFi.RSSI();
        size_t freePsramKB = ESP.getFreePsram() / 1024;
        String ip = WiFi.localIP().toString();

        return "Bateria em " + String(bat) + "%. Sinal Wi-Fi de " + String(rssi) +
               " dBm, IP " + ip + ", canal " + String(WiFi.channel()) +
               ". PSRAM livre: " + String(freePsramKB) + " KB.";
    }

    // 2) Auditoria de Wi-Fi 2.4 GHz (seguranca + congestao de canais)
    String auditWifiNetworks() {
        int n = WiFi.scanNetworks(false, true);
        if (n <= 0) return "Nenhuma rede Wi-Fi 2.4 GHz encontrada por perto.";

        int openCount = 0;
        int weakCount = 0;
        int chLoad[14] = {0};

        for (int i = 0; i < n; i++) {
            int ch = WiFi.channel(i);
            if (ch >= 1 && ch <= 13) chLoad[ch]++;

            wifi_auth_mode_t auth = WiFi.encryptionType(i);
            if (auth == WIFI_AUTH_OPEN) openCount++;
            else if (auth == WIFI_AUTH_WEP || auth == WIFI_AUTH_WPA_PSK) weakCount++;
        }

        // Compara canais nao sobrepostos (1, 6 e 11)
        int bestCh = 1;
        if (chLoad[6] < chLoad[bestCh]) bestCh = 6;
        if (chLoad[11] < chLoad[bestCh]) bestCh = 11;

        String out = "Detectei " + String(n) + " redes Wi-Fi. Abertas: " + String(openCount) +
                     ", criptografia antiga: " + String(weakCount) +
                     ". Canal mais livre entre 1, 6 e 11: canal " + String(bestCh) +
                     " (" + String(chLoad[bestCh]) + " redes). Mais fortes: ";

        int limit = min(n, 4);
        for (int i = 0; i < limit; i++) {
            String ssid = WiFi.SSID(i);
            if (ssid.isEmpty()) ssid = "[Oculta]";
            String sec = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN) ? "Aberta" : "Protegida";
            out += ssid + " (ch" + String(WiFi.channel(i)) + ", " +
                   String(WiFi.RSSI(i)) + " dBm, " + sec + ")";
            if (i < limit - 1) out += "; ";
        }
        WiFi.scanDelete();
        return out + ".";
    }

    // 3) Teste de conectividade e portas TCP comuns em um host da rede
    String testTcpPorts(const String& host) {
        String target = host;
        target.trim();
        if (target.isEmpty()) target = WiFi.gatewayIP().toString();

        IPAddress ip;
        if (!WiFi.hostByName(target.c_str(), ip)) {
            return "Nao consegui resolver o endereco " + target + ".";
        }

        const uint16_t ports[] = {21, 22, 23, 53, 80, 443, 1883, 8080};
        String openPorts = "";
        int openCount = 0;

        for (uint16_t port : ports) {
            WiFiClient client;
            uint32_t t0 = millis();
            if (client.connect(ip, port, 350)) {
                uint32_t dt = millis() - t0;
                if (openCount > 0) openPorts += ", ";
                openPorts += String(port) + " (" + String(dt) + "ms)";
                openCount++;
                client.stop();
            }
        }

        if (openCount == 0) {
            return "Host " + target + " (" + ip.toString() +
                   ") nao respondeu em nenhuma das 8 portas comuns testadas.";
        }
        return "Host " + target + " (" + ip.toString() + ") tem " + String(openCount) +
               " portas abertas: " + openPorts + ".";
    }

    // 4) Monitor passivo de canal Wi-Fi (detector de rajadas deauth)
    String monitorWifiChannel(int channel, const String& ssid, const String& pass) {
        int ch = constrain(channel, 1, 13);
        g_sniffTotal.store(0, std::memory_order_relaxed);
        g_sniffMgmt.store(0, std::memory_order_relaxed);
        g_sniffDeauth.store(0, std::memory_order_relaxed);

        // Pausa a conexao Wi-Fi por 4 segundos para escutar o canal em modo promiscuo
        WiFi.disconnect(false);
        delay(100);
        esp_wifi_set_promiscuous_rx_cb(&wifiPromiscuousCb);
        esp_wifi_set_promiscuous(true);
        esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);

        delay(4000);

        esp_wifi_set_promiscuous(false);
        esp_wifi_set_promiscuous_rx_cb(nullptr);

        // Reconecta ao Wi-Fi para manter a Sophia online
        WiFi.begin(ssid.c_str(), pass.c_str());
        uint32_t t0 = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t0 < 10000) {
            delay(150);
        }

        uint32_t total  = g_sniffTotal.load(std::memory_order_relaxed);
        uint32_t mgmt   = g_sniffMgmt.load(std::memory_order_relaxed);
        uint32_t deauth = g_sniffDeauth.load(std::memory_order_relaxed);

        String alert = (deauth > 5)
            ? " Atencao: volume elevado de quadros deauth detectado."
            : " Trafego aparentemente normal.";

        return "Monitor de 4s no canal " + String(ch) + ": " + String(total) +
               " pacotes totais, " + String(mgmt) + " de gerenciamento e " +
               String(deauth) + " deauth/disassoc." + alert;
    }

    // 5) Scanner de dispositivos Bluetooth Low Energy (BLE)
    String scanBleDevices(uint32_t durationMs = 4000) {
        ensureBleReady();
        NimBLEScan* pScan = NimBLEDevice::getScan();
        pScan->setActiveScan(true);
        pScan->setInterval(100);
        pScan->setWindow(99);
        pScan->setMaxResults(30);

        NimBLEScanResults results = pScan->getResults(durationMs, false);
        int count = results.getCount();
        if (count <= 0) {
            pScan->clearResults();
            return "Nenhum dispositivo Bluetooth Low Energy encontrado por perto.";
        }

        // Seleciona ate 5 dispositivos com sinal mais forte (maior RSSI)
        int topIdx[5] = {-1, -1, -1, -1, -1};
        int topCount = min(count, 5);
        for (int k = 0; k < topCount; k++) {
            int best = -1;
            int bestRssi = -200;
            for (int i = 0; i < count; i++) {
                bool used = false;
                for (int j = 0; j < k; j++) if (topIdx[j] == i) used = true;
                if (used) continue;

                const NimBLEAdvertisedDevice* dev = results.getDevice(i);
                if (dev && dev->getRSSI() > bestRssi) {
                    bestRssi = dev->getRSSI();
                    best = i;
                }
            }
            topIdx[k] = best;
        }

        String out = "Encontrei " + String(count) + " dispositivos BLE. Mais proximos: ";
        for (int k = 0; k < topCount; k++) {
            if (topIdx[k] < 0) continue;
            const NimBLEAdvertisedDevice* dev = results.getDevice(topIdx[k]);
            String name = dev->getName().empty()
                ? String(dev->getAddress().toString().c_str())
                : String(dev->getName().c_str());
            out += name + " (" + String(dev->getRSSI()) + " dBm)";
            if (k < topCount - 1) out += "; ";
        }

        pScan->clearResults();
        return out + ".";
    }

    // 6) Beacon de teste BLE temporario (para testar alcance e receptores)
    String runBleBeaconTest(int seconds = 10) {
        int secs = constrain(seconds, 3, 20);
        ensureBleReady();

        NimBLEAdvertising* pAdv = NimBLEDevice::getAdvertising();
        pAdv->setName("Sophia-StickS3-Test");
        pAdv->enableScanResponse(true);
        pAdv->start();

        delay(secs * 1000);
        pAdv->stop();

        return "Beacon BLE Sophia-StickS3-Test transmitido por " + String(secs) +
               " segundos e encerrado.";
    }

    // 7) Clonar controle remoto IR
    String learnIrCode(const String& slotName, uint32_t timeoutMs = 8000) {
        String key = slotName;
        key.toLowerCase();
        key.trim();
        if (key.isEmpty()) key = "tv";

        irrecv.enableIRIn();
        decode_results results;
        uint32_t start = millis();

        while (millis() - start < timeoutMs) {
            if (irrecv.decode(&results)) {
                if (results.decode_type != UNKNOWN && results.bits > 0 && !results.repeat) {
                    Preferences p;
                    p.begin("ir_store", false);
                    p.putInt((key + "_t").c_str(), (int)results.decode_type);
                    p.putULong64((key + "_v").c_str(), results.value);
                    p.putUShort((key + "_b").c_str(), results.bits);
                    p.end();

                    irrecv.disableIRIn();
                    return "Codigo IR salvo no perfil " + key + " (" +
                           typeToString(results.decode_type) + ", " + String(results.bits) + " bits).";
                }
                irrecv.resume();
            }
            delay(20);
        }
        irrecv.disableIRIn();
        return "Tempo esgotado. Nenhum sinal IR reconhecido.";
    }

    // 8) Disparar comando IR gravado
    String sendIrCode(const String& slotName) {
        String key = slotName;
        key.toLowerCase();
        key.trim();

        Preferences p;
        p.begin("ir_store", true);
        int proto = p.getInt((key + "_t").c_str(), -1);
        uint64_t val = p.getULong64((key + "_v").c_str(), 0);
        uint16_t bits = p.getUShort((key + "_b").c_str(), 0);
        p.end();

        if (proto < 0 || bits == 0) {
            return "Nao encontrei codigo IR salvo com o nome " + key + ".";
        }

        irsend.send((decode_type_t)proto, val, bits);
        return "Comando infravermelho enviado para " + key + ".";
    }
};