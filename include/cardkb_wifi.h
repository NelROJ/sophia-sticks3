// === INICIO: include/cardkb_wifi.h ===
#pragma once

#include <Arduino.h>
#include <M5Unified.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <vector>
#include <algorithm>
#include <functional>
#include "config_manager.h"

class CardKB {
public:
    static constexpr uint8_t ADDR      = 0x5F;
    static constexpr uint8_t KEY_ESC   = 0x1B;
    static constexpr uint8_t KEY_TAB   = 0x09;
    static constexpr uint8_t KEY_BACK  = 0x08;
    static constexpr uint8_t KEY_ENTER = 0x0D;
    static constexpr uint8_t KEY_LEFT  = 0xB4;
    static constexpr uint8_t KEY_UP    = 0xB5;
    static constexpr uint8_t KEY_DOWN  = 0xB6;
    static constexpr uint8_t KEY_RIGHT = 0xB7;

    bool begin() {
        // Usa o barramento TwoWire livre (nao ocupado pelo In_I2C interno do StickS3)
        wire_ = (M5.In_I2C.getPort() == 0) ? &Wire1 : &Wire;

        int sda = M5.Ex_I2C.getSDA();
        int scl = M5.Ex_I2C.getSCL();
        if (sda < 0 || scl < 0) {
            sda = 9;
            scl = 10;
        }
        M5.Ex_I2C.release();
        wire_->begin(sda, scl, 100000);
        delay(20);

        present_ = probe();
        lastProbeMs_ = millis();
        Serial.printf("[CardKB] Port.A SDA=%d SCL=%d | %s (0x5F)\n",
                      sda, scl, present_ ? "Detectado" : "Nao conectado");
        return present_;
    }

    bool isPresent() {
        if (!present_ && millis() - lastProbeMs_ > 2000) {
            lastProbeMs_ = millis();
            present_ = probe();
        }
        return present_;
    }

    uint8_t readKey() {
        if (!wire_ || !isPresent()) return 0;
        uint8_t n = wire_->requestFrom(ADDR, (uint8_t)1);
        if (n == 1 && wire_->available()) {
            return (uint8_t)wire_->read();
        }
        // Se desconectou o cabo, volta a testar a cada 2s sem poluir o Serial
        present_ = false;
        lastProbeMs_ = millis();
        return 0;
    }

private:
    TwoWire* wire_ = nullptr;
    bool present_ = false;
    unsigned long lastProbeMs_ = 0;

    bool probe() {
        if (!wire_) return false;
        wire_->beginTransmission(ADDR);
        return (wire_->endTransmission() == 0);
    }
};

namespace SmartWifi {

struct NetEntry {
    String ssid;
    int32_t rssi;
    bool open;
};

using RenderFn = std::function<void(const String&, uint16_t, const String&)>;

inline String htmlEscape(const String& in) {
    String s = in;
    s.replace("&", "&amp;");
    s.replace("<", "&lt;");
    s.replace(">", "&gt;");
    s.replace("\"", "&quot;");
    s.replace("'", "&#39;");
    return s;
}

inline void scanNetworks(std::vector<NetEntry>& out) {
    out.clear();
    int n = WiFi.scanNetworks(false, false);
    for (int i = 0; i < n; i++) {
        String ssid = WiFi.SSID(i);
        if (ssid.isEmpty()) continue;
        int32_t rssi = WiFi.RSSI(i);
        bool isOpen  = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);

        auto it = std::find_if(out.begin(), out.end(),
                               [&](const NetEntry& e) { return e.ssid == ssid; });
        if (it != out.end()) {
            if (rssi > it->rssi) it->rssi = rssi;
        } else {
            out.push_back({ssid, rssi, isOpen});
        }
    }
    WiFi.scanDelete();

    std::sort(out.begin(), out.end(), [](const NetEntry& a, const NetEntry& b) {
        return a.rssi > b.rssi;
    });
    if (out.size() > 15) out.resize(15);
}

inline bool hasNetwork(const std::vector<NetEntry>& nets, const String& ssid) {
    if (ssid.isEmpty()) return false;
    for (const auto& e : nets) {
        if (e.ssid == ssid) return true;
    }
    return false;
}

inline bool tryConnect(const String& ssid, const String& pass, uint32_t timeoutMs = 11000) {
    if (ssid.isEmpty()) return false;
    WiFi.disconnect(false);
    delay(120);
    if (pass.isEmpty()) {
        WiFi.begin(ssid.c_str());
    } else {
        WiFi.begin(ssid.c_str(), pass.c_str());
    }
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeoutMs) {
        delay(200);
    }
    return (WiFi.status() == WL_CONNECTED);
}

inline void drawNetworkListScreen(const std::vector<NetEntry>& nets, int sel,
                                  bool kbPresent, const String& notice) {
    M5.Display.startWrite();
    M5.Display.fillScreen(TFT_BLACK);

    M5.Display.fillRect(0, 0, M5.Display.width(), 20, TFT_BLUE);
    M5.Display.setFont(&fonts::Font0);
    M5.Display.setTextSize(1);
    M5.Display.setTextColor(TFT_WHITE, TFT_BLUE);
    M5.Display.setCursor(4, 6);
    M5.Display.printf("WI-FI (%u) %s", (unsigned)nets.size(), kbPresent ? "[KB]" : "[AP]");

    int y = 24;
    if (!notice.isEmpty()) {
        M5.Display.setTextColor(TFT_YELLOW, TFT_BLACK);
        M5.Display.setCursor(4, y);
        M5.Display.print(notice);
        y += 14;
    }

    int maxRows = (M5.Display.height() - y - 34) / 16;
    if (maxRows < 3) maxRows = 3;
    int startIdx = (sel >= maxRows) ? (sel - maxRows + 1) : 0;

    for (int i = startIdx; i < (int)nets.size() && (i - startIdx) < maxRows; i++) {
        bool active = (i == sel);
        if (active) {
            M5.Display.fillRect(0, y - 1, M5.Display.width(), 15, TFT_DARKCYAN);
            M5.Display.setTextColor(TFT_WHITE, TFT_DARKCYAN);
        } else {
            M5.Display.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
        }
        M5.Display.setCursor(3, y + 3);
        String line = String(active ? ">" : " ") + nets[i].ssid;
        if (line.length() > 18) line = line.substring(0, 17) + "~";
        M5.Display.printf("%s %s", line.c_str(), nets[i].open ? "AB" : "*");
        y += 16;
    }

    if (nets.empty()) {
        M5.Display.setTextColor(TFT_RED, TFT_BLACK);
        M5.Display.setCursor(4, 34);
        M5.Display.print("Nenhuma rede 2.4GHz.");
    }

    int footerY = M5.Display.height() - 30;
    M5.Display.drawFastHLine(0, footerY - 2, M5.Display.width(), TFT_DARKGREY);
    M5.Display.setTextColor(TFT_CYAN, TFT_BLACK);
    M5.Display.setCursor(3, footerY + 2);
    M5.Display.print(kbPresent ? "KB:Up/Dn Ent=OK Tab=Scan" : "KEY2=Desce KEY1=Escolhe");
    M5.Display.setCursor(3, footerY + 14);
    M5.Display.print("Cel: Sophia-StickS3-Setup");
    M5.Display.endWrite();
}

inline void drawPasswordScreen(const String& ssid, const String& pass, bool kbPresent) {
    M5.Display.startWrite();
    M5.Display.fillScreen(TFT_BLACK);

    M5.Display.fillRect(0, 0, M5.Display.width(), 20, TFT_DARKGREEN);
    M5.Display.setFont(&fonts::Font0);
    M5.Display.setTextSize(1);
    M5.Display.setTextColor(TFT_WHITE, TFT_DARKGREEN);
    M5.Display.setCursor(4, 6);
    M5.Display.print("SENHA WI-FI");

    M5.Display.setTextColor(TFT_CYAN, TFT_BLACK);
    M5.Display.setCursor(4, 26);
    M5.Display.print("Rede: " + ssid.substring(0, 16));

    M5.Display.drawRect(3, 42, M5.Display.width() - 6, 56, TFT_WHITE);
    M5.Display.setFont(&fonts::Font2);
    M5.Display.setTextColor(TFT_WHITE, TFT_BLACK);
    M5.Display.setTextWrap(true, false);
    M5.Display.setCursor(7, 46);
    M5.Display.print(pass + "_");

    M5.Display.setFont(&fonts::Font0);
    M5.Display.setTextColor(TFT_YELLOW, TFT_BLACK);
    M5.Display.setCursor(4, 108);
    M5.Display.print(kbPresent ? "Digite no CardKB v1.1:" : "Plugue o CardKB ou use");
    M5.Display.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    M5.Display.setCursor(4, 122);
    M5.Display.print(kbPresent ? "Enter=Conectar Esc=Volta" : "Wi-Fi Sophia-StickS3-Setup");
    M5.Display.setCursor(4, 136);
    M5.Display.print(kbPresent ? "Back=Apagar Shift/Sym" : "http://192.168.4.1");
    M5.Display.endWrite();
}

// Modo hibrido: permite conectar pelo CardKB OU pelo celular simultaneamente
inline bool runHybridSelector(ConfigManager& cfgMgr, CardKB& kb, RenderFn renderScreen) {
    std::vector<NetEntry> nets;
    renderScreen("WI-FI SCAN", TFT_YELLOW, "Buscando redes 2.4 GHz...");
    WiFi.mode(WIFI_AP_STA);
    scanNetworks(nets);

    WiFi.softAP("Sophia-StickS3-Setup", "sophia1234");
    WebServer server(80);

    bool webPendingConnect = false;
    String webSsid, webPass;

    server.on("/", HTTP_GET, [&]() {
        String html = R"rawliteral(
<!DOCTYPE html><html lang="pt-BR"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Sophia - Conectar Wi-Fi</title>
<style>
body{font-family:sans-serif;background:#10141c;color:#eef2f7;padding:16px;max-width:460px;margin:auto}
h2{color:#4fd1c5;margin-bottom:4px}
.net{width:100%;text-align:left;padding:10px;margin:4px 0;background:#1e293b;color:#fff;border:1px solid #334155;border-radius:6px;font-size:14px}
input{width:100%;padding:10px;margin-top:6px;border-radius:6px;border:1px solid #334155;background:#0f172a;color:#fff;box-sizing:border-box}
.go{margin-top:12px;width:100%;padding:12px;background:#0d9488;color:#fff;border:none;border-radius:8px;font-size:16px;font-weight:bold}
.rescan{display:inline-block;margin:8px 0;color:#38bdf8;font-size:13px}
</style></head><body>
<h2>Conectar Sophia ao Wi-Fi</h2>
<a class="rescan" href="/scan">Atualizar lista de redes</a>
<div>)rawliteral";

        for (const auto& e : nets) {
            String esc = htmlEscape(e.ssid);
            html += "<button type='button' class='net' onclick=\"document.getElementById('s').value='" +
                    esc + "'\">" + esc + " (" + String(e.rssi) + " dBm)" +
                    (e.open ? " [Aberta]" : "") + "</button>";
        }

        html += R"rawliteral(</div>
<form method="POST" action="/connect">
<input id="s" name="ssid" required placeholder="Nome da rede (SSID)">
<input name="pass" type="password" placeholder="Senha (vazio se aberta)">
<button class="go" type="submit">Conectar agora</button>
</form></body></html>)rawliteral";
        server.send(200, "text/html", html);
    });

    server.on("/scan", HTTP_GET, [&]() {
        scanNetworks(nets);
        server.sendHeader("Location", "/");
        server.send(302, "text/plain", "");
    });

    server.on("/connect", HTTP_POST, [&]() {
        webSsid = server.arg("ssid");
        webPass = server.arg("pass");
        webPendingConnect = true;
        server.send(200, "text/html",
            "<html><body style='font-family:sans-serif;background:#10141c;color:#fff;padding:20px'>"
            "<h3>Conectando em " + htmlEscape(webSsid) + "...</h3>"
            "<p>Acompanhe o status na tela do StickS3.</p></body></html>");
    });

    server.begin();

    int sel = 0;
    bool typingPass = false;
    String typedPass = "";
    String notice = "";
    bool dirty = true;

    while (true) {
        server.handleClient();
        M5.update();

        bool kbNow = kb.isPresent();
        uint8_t key = kb.readKey();

        // Conexao disparada pelo navegador do celular
        if (webPendingConnect) {
            webPendingConnect = false;
            delay(300);
            renderScreen("CONECTANDO", TFT_YELLOW, "Rede (Celular):\n" + webSsid);
            if (tryConnect(webSsid, webPass, 12000)) {
                cfgMgr.saveLastWifi(webSsid, webPass);
                server.stop();
                WiFi.softAPdisconnect(true);
                WiFi.mode(WIFI_STA);
                return true;
            }
            notice = "Falha em " + webSsid.substring(0, 12);
            dirty = true;
        }

        if (!typingPass) {
            // Navegar lista (CardKB Up/Down ou KEY2 clique simples)
            if (key == CardKB::KEY_UP && !nets.empty()) {
                sel = (sel > 0) ? (sel - 1) : ((int)nets.size() - 1);
                dirty = true;
            } else if ((key == CardKB::KEY_DOWN || M5.BtnB.wasSingleClicked()) && !nets.empty()) {
                sel = (sel + 1) % (int)nets.size();
                dirty = true;
            } else if (key == CardKB::KEY_TAB || M5.BtnB.wasHold()) {
                renderScreen("WI-FI SCAN", TFT_YELLOW, "Atualizando redes...");
                scanNetworks(nets);
                sel = 0;
                notice = "";
                dirty = true;
            } else if ((key == CardKB::KEY_ENTER || M5.BtnA.wasPressed()) && !nets.empty()) {
                if (nets[sel].open) {
                    renderScreen("CONECTANDO", TFT_YELLOW, "Rede aberta:\n" + nets[sel].ssid);
                    if (tryConnect(nets[sel].ssid, "", 12000)) {
                        cfgMgr.saveLastWifi(nets[sel].ssid, "");
                        server.stop();
                        WiFi.softAPdisconnect(true);
                        WiFi.mode(WIFI_STA);
                        return true;
                    }
                    notice = "Falha ao conectar.";
                    dirty = true;
                } else {
                    typingPass = true;
                    typedPass = "";
                    dirty = true;
                }
            }
        } else {
            // Digitacao de senha pelo Unit CardKB v1.1
            if (key == CardKB::KEY_ESC || M5.BtnB.wasHold()) {
                typingPass = false;
                dirty = true;
            } else if (key == CardKB::KEY_BACK) {
                if (!typedPass.isEmpty()) {
                    typedPass.remove(typedPass.length() - 1);
                    dirty = true;
                }
            } else if (key == CardKB::KEY_ENTER) {
                String targetSsid = nets[sel].ssid;
                renderScreen("CONECTANDO", TFT_YELLOW, "Rede (CardKB):\n" + targetSsid);
                if (tryConnect(targetSsid, typedPass, 12000)) {
                    cfgMgr.saveLastWifi(targetSsid, typedPass);
                    server.stop();
                    WiFi.softAPdisconnect(true);
                    WiFi.mode(WIFI_STA);
                    return true;
                }
                typingPass = false;
                notice = "Senha incorreta!";
                dirty = true;
            } else if (key >= 0x20 && key <= 0x7E && typedPass.length() < 63) {
                typedPass += (char)key;
                dirty = true;
            }
        }

        if (dirty) {
            if (!typingPass) {
                drawNetworkListScreen(nets, sel, kbNow, notice);
            } else {
                drawPasswordScreen(nets[sel].ssid, typedPass, kbNow);
            }
            dirty = false;
        }
        delay(15);
    }
}

// Fluxo principal de boot: 1) Casa -> 2) Celular (NelROJ) -> 3) Ultima externa -> 4) Seletor Hibrido
inline bool connectSmart(ConfigManager& cfgMgr, CardKB& kb, RenderFn renderScreen) {
    WiFi.mode(WIFI_STA);
    renderScreen("WI-FI", TFT_YELLOW, "Escaneando redes proximas...");

    std::vector<NetEntry> nets;
    scanNetworks(nets);

    // 1. Rede Principal (Casa)
    if (hasNetwork(nets, cfgMgr.cfg.wifiSsid)) {
        renderScreen("WI-FI CASA", TFT_YELLOW, "Conectando em:\n" + cfgMgr.cfg.wifiSsid);
        if (tryConnect(cfgMgr.cfg.wifiSsid, cfgMgr.cfg.wifiPass)) return true;
    }

    // 2. Fora de casa -> tenta primeiro a rede do celular (NelROJ)
    if (hasNetwork(nets, cfgMgr.cfg.mobileSsid)) {
        renderScreen("WI-FI CEL", TFT_YELLOW, "Fora de casa.\nConectando em:\n" + cfgMgr.cfg.mobileSsid);
        if (tryConnect(cfgMgr.cfg.mobileSsid, cfgMgr.cfg.mobilePass)) return true;
    }

    // 3. Ultima rede externa salva anteriormente
    if (hasNetwork(nets, cfgMgr.cfg.lastSsid) &&
        cfgMgr.cfg.lastSsid != cfgMgr.cfg.wifiSsid &&
        cfgMgr.cfg.lastSsid != cfgMgr.cfg.mobileSsid) {
        renderScreen("WI-FI EXT", TFT_YELLOW, "Reconectando em:\n" + cfgMgr.cfg.lastSsid);
        if (tryConnect(cfgMgr.cfg.lastSsid, cfgMgr.cfg.lastPass)) return true;
    }

    // 4. Nenhuma rede conhecida disponivel -> Seletor Hibrido (CardKB + Celular)
    return runHybridSelector(cfgMgr, kb, renderScreen);
}

} // namespace SmartWifi
// === FIM: include/cardkb_wifi.h ===