// === INICIO: include/config_manager.h ===
#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoJson.h>

#if __has_include("secrets.h")
  #include "secrets.h"
#endif

#ifndef DEFAULT_WIFI_SSID
  #define DEFAULT_WIFI_SSID ""
#endif
#ifndef DEFAULT_WIFI_PASS
  #define DEFAULT_WIFI_PASS ""
#endif
#ifndef DEFAULT_MOBILE_SSID
  #define DEFAULT_MOBILE_SSID ""
#endif
#ifndef DEFAULT_MOBILE_PASS
  #define DEFAULT_MOBILE_PASS ""
#endif
#ifndef DEFAULT_WEATHER_CITY
  #define DEFAULT_WEATHER_CITY "Sao Paulo"
#endif
#ifndef DEFAULT_GEMINI_KEY
  #define DEFAULT_GEMINI_KEY ""
#endif
#ifndef DEFAULT_GEMINI_MODEL
  #define DEFAULT_GEMINI_MODEL "gemini-3.5-flash-lite"
#endif
#ifndef DEFAULT_TTS_KEY
  #define DEFAULT_TTS_KEY ""
#endif
#ifndef DEFAULT_TTS_MODEL
  #define DEFAULT_TTS_MODEL "gemini-3.8-flash-lite-tts"
#endif
#ifndef DEFAULT_TTS_VOICE
  #define DEFAULT_TTS_VOICE "Kore"
#endif

struct PsramAllocator : ArduinoJson::Allocator {
    void* allocate(size_t size) override { return ps_malloc(size); }
    void deallocate(void* pointer) override { free(pointer); }
    void* reallocate(void* ptr, size_t new_size) override { return ps_realloc(ptr, new_size); }
};

struct SophiaConfig {
    String wifiSsid;
    String wifiPass;
    String mobileSsid;
    String mobilePass;
    String lastSsid;
    String lastPass;
    String weatherCity;
    String geminiKey;
    String geminiModel;
    String ttsKey;
    String ttsModel;
    String ttsVoice;
    bool   voiceEnabled;
    uint8_t volume;
    uint8_t brightness;
};

class ConfigManager {
public:
    SophiaConfig cfg;

    void load() {
        Preferences prefs;
        prefs.begin("sophia_cfg", false);

        cfg.wifiSsid     = prefs.getString("ssid", DEFAULT_WIFI_SSID);
        cfg.wifiPass     = prefs.getString("pass", DEFAULT_WIFI_PASS);
        cfg.mobileSsid   = prefs.getString("m_ssid", DEFAULT_MOBILE_SSID);
        cfg.mobilePass   = prefs.getString("m_pass", DEFAULT_MOBILE_PASS);
        cfg.lastSsid     = prefs.getString("l_ssid", "");
        cfg.lastPass     = prefs.getString("l_pass", "");
        cfg.weatherCity  = prefs.getString("w_city", DEFAULT_WEATHER_CITY);
        cfg.geminiKey    = prefs.getString("g_key", DEFAULT_GEMINI_KEY);
        cfg.geminiModel  = prefs.getString("g_mod", DEFAULT_GEMINI_MODEL);
        cfg.ttsKey       = prefs.getString("t_key", DEFAULT_TTS_KEY);
        cfg.ttsModel     = prefs.getString("t_mod", DEFAULT_TTS_MODEL);
        cfg.ttsVoice     = prefs.getString("t_voice", DEFAULT_TTS_VOICE);
        cfg.voiceEnabled = prefs.getBool("voice", true);
        cfg.volume       = prefs.getUChar("vol", 255);
        cfg.brightness   = prefs.getUChar("bright", 140);

        // Atualiza o volume antigo salvo na NVS para 255 na primeira execucao desta versao
        if (prefs.getUChar("d_vol", 0) != 255) {
            cfg.volume = 255;
            prefs.putUChar("vol", 255);
            prefs.putUChar("d_vol", 255);
        }

        // Sincronizacao inteligente: atualiza a NVS apenas se secrets.h mudou
        auto syncField = [&](const char* prefKey, const char* defTrackKey,
                             const String& defVal, String& target) {
            if (!defVal.isEmpty() && defVal != prefs.getString(defTrackKey, "")) {
                target = defVal;
                prefs.putString(prefKey, target);
                prefs.putString(defTrackKey, defVal);
            }
        };

        syncField("ssid",    "d_ssid",   DEFAULT_WIFI_SSID,    cfg.wifiSsid);
        syncField("pass",    "d_pass",   DEFAULT_WIFI_PASS,    cfg.wifiPass);
        syncField("m_ssid",  "d_mssid",  DEFAULT_MOBILE_SSID,  cfg.mobileSsid);
        syncField("m_pass",  "d_mpass",  DEFAULT_MOBILE_PASS,  cfg.mobilePass);
        syncField("w_city",  "d_wcity",  DEFAULT_WEATHER_CITY, cfg.weatherCity);
        syncField("g_key",   "d_key",    DEFAULT_GEMINI_KEY,   cfg.geminiKey);
        syncField("g_mod",   "d_mod",    DEFAULT_GEMINI_MODEL, cfg.geminiModel);
        syncField("t_key",   "d_tts",    DEFAULT_TTS_KEY,      cfg.ttsKey);
        syncField("t_mod",   "d_tmod",   DEFAULT_TTS_MODEL,    cfg.ttsModel);
        syncField("t_voice", "d_tvoi",   DEFAULT_TTS_VOICE,    cfg.ttsVoice);

        if (cfg.ttsKey.isEmpty() && cfg.ttsVoice.startsWith("pt-BR")) {
            cfg.ttsVoice = DEFAULT_TTS_VOICE;
            prefs.putString("t_voice", cfg.ttsVoice);
        }
        if (cfg.ttsModel.isEmpty()) cfg.ttsModel = DEFAULT_TTS_MODEL;
        if (cfg.ttsVoice.isEmpty()) cfg.ttsVoice = DEFAULT_TTS_VOICE;
        if (cfg.weatherCity.isEmpty()) cfg.weatherCity = DEFAULT_WEATHER_CITY;

        prefs.end();
    }

    void save() {
        Preferences prefs;
        prefs.begin("sophia_cfg", false);
        prefs.putString("ssid", cfg.wifiSsid);
        prefs.putString("pass", cfg.wifiPass);
        prefs.putString("m_ssid", cfg.mobileSsid);
        prefs.putString("m_pass", cfg.mobilePass);
        prefs.putString("l_ssid", cfg.lastSsid);
        prefs.putString("l_pass", cfg.lastPass);
        prefs.putString("w_city", cfg.weatherCity);
        prefs.putString("g_key", cfg.geminiKey);
        prefs.putString("g_mod", cfg.geminiModel);
        prefs.putString("t_key", cfg.ttsKey);
        prefs.putString("t_mod", cfg.ttsModel);
        prefs.putString("t_voice", cfg.ttsVoice);
        prefs.putBool("voice", cfg.voiceEnabled);
        prefs.putUChar("vol", cfg.volume);
        prefs.putUChar("bright", cfg.brightness);
        prefs.end();
    }

    // Salva rede temporaria visitada sem sobrescrever Casa nem Celular
    void saveLastWifi(const String& ssid, const String& pass) {
        cfg.lastSsid = ssid;
        cfg.lastPass = pass;
        Preferences prefs;
        prefs.begin("sophia_cfg", false);
        prefs.putString("l_ssid", cfg.lastSsid);
        prefs.putString("l_pass", cfg.lastPass);
        prefs.end();
    }

    bool isConfigured() const {
        bool hasAnyWifi = cfg.wifiSsid.length() > 0 || cfg.mobileSsid.length() > 0;
        return hasAnyWifi && cfg.geminiKey.length() > 0;
    }

    void runConfigPortal() {
        WiFi.mode(WIFI_AP);
        WiFi.softAP("Sophia-StickS3-Setup", "sophia1234");
        WebServer server(80);

        server.on("/", HTTP_GET, [&]() {
            String html = R"rawliteral(
<!DOCTYPE html><html lang="pt-BR"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Sophia StickS3 - Setup</title>
<style>
body{font-family:sans-serif;background:#10141c;color:#eef2f7;padding:18px;max-width:460px;margin:auto}
h2{color:#4fd1c5;margin-bottom:6px}
label{display:block;margin-top:11px;font-size:14px;color:#cbd5e1}
input,select{width:100%;padding:9px;margin-top:4px;border-radius:6px;border:1px solid #334155;background:#1e293b;color:#fff;box-sizing:border-box}
button{margin-top:18px;width:100%;padding:12px;background:#0d9488;color:#fff;border:none;border-radius:8px;font-size:16px;font-weight:bold}
.hint{font-size:12px;color:#94a3b8}
</style></head><body>
<h2>Sophia | M5Stack StickS3</h2>
<p class="hint">Prioridade Wi-Fi: 1) Casa, 2) Celular, 3) Varredura (CardKB ou Celular).</p>
<form method="POST" action="/save">
<label>Wi-Fi Principal (Casa) SSID</label>
<input name="ssid" value=")rawliteral" + cfg.wifiSsid + R"rawliteral(">
<label>Senha Wi-Fi Principal</label>
<input name="pass" type="password" value=")rawliteral" + cfg.wifiPass + R"rawliteral(">
<label>Wi-Fi do Celular (Fallback) SSID</label>
<input name="m_ssid" value=")rawliteral" + cfg.mobileSsid + R"rawliteral(">
<label>Senha Wi-Fi do Celular</label>
<input name="m_pass" type="password" value=")rawliteral" + cfg.mobilePass + R"rawliteral(">
<label>Cidade Padrao (Previsao do Tempo)</label>
<input name="w_city" value=")rawliteral" + cfg.weatherCity + R"rawliteral(">
<label>Gemini API Key</label>
<input name="g_key" required value=")rawliteral" + cfg.geminiKey + R"rawliteral(">
<label>Modelo Gemini (Chat)</label>
<input name="g_mod" value=")rawliteral" + cfg.geminiModel + R"rawliteral(">
<label>Modelo Gemini TTS (Voz)</label>
<input name="t_mod" value=")rawliteral" + cfg.ttsModel + R"rawliteral(">
<label>Voz (Gemini: Kore, Aoede, Zephyr, Leda)</label>
<input name="t_voice" value=")rawliteral" + cfg.ttsVoice + R"rawliteral(">
<label>Google Cloud TTS API Key (opcional)</label>
<input name="t_key" value=")rawliteral" + cfg.ttsKey + R"rawliteral(">
<label>Retorno por Voz</label>
<select name="voice">
<option value="1" )rawliteral" + String(cfg.voiceEnabled ? "selected" : "") + R"rawliteral(>Ativado (Voz + Texto)</option>
<option value="0" )rawliteral" + String(!cfg.voiceEnabled ? "selected" : "") + R"rawliteral(>Desativado (Somente Texto)</option>
</select>
<label>Volume (0 a 255)</label>
<input name="vol" type="number" min="0" max="255" value=")rawliteral" + String(cfg.volume) + R"rawliteral(">
<label>Brilho da Tela (30 a 255)</label>
<input name="bright" type="number" min="30" max="255" value=")rawliteral" + String(cfg.brightness) + R"rawliteral(">
<button type="submit">Salvar e Reiniciar</button>
</form></body></html>)rawliteral";
            server.send(200, "text/html", html);
        });

        server.on("/save", HTTP_POST, [&]() {
            cfg.wifiSsid     = server.arg("ssid");
            cfg.wifiPass     = server.arg("pass");
            cfg.mobileSsid   = server.arg("m_ssid");
            cfg.mobilePass   = server.arg("m_pass");
            cfg.weatherCity  = server.arg("w_city").length() ? server.arg("w_city") : DEFAULT_WEATHER_CITY;
            cfg.geminiKey    = server.arg("g_key");
            cfg.geminiModel  = server.arg("g_mod").length() ? server.arg("g_mod") : DEFAULT_GEMINI_MODEL;
            cfg.ttsKey       = server.arg("t_key");
            cfg.ttsModel     = server.arg("t_mod").length() ? server.arg("t_mod") : DEFAULT_TTS_MODEL;
            cfg.ttsVoice     = server.arg("t_voice").length() ? server.arg("t_voice") : DEFAULT_TTS_VOICE;
            cfg.voiceEnabled = (server.arg("voice") == "1");
            cfg.volume       = constrain(server.arg("vol").toInt(), 0, 255);
            cfg.brightness   = constrain(server.arg("bright").toInt(), 30, 255);
            save();

            server.send(200, "text/html",
                "<html><body style='font-family:sans-serif;background:#10141c;color:#fff;padding:20px'>"
                "<h3>Configuracoes salvas!</h3><p>O StickS3 esta reiniciando...</p></body></html>");
            delay(1500);
            ESP.restart();
        });

        server.begin();
        while (true) {
            server.handleClient();
            delay(10);
        }
    }
};
// === FIM: include/config_manager.h ===