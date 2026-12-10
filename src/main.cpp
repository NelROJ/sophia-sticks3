// === INICIO: src/main.cpp ===
#include <M5Unified.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "mbedtls/base64.h"

#include "pins_sticks3.h"
#include "config_manager.h"
#include "voice_tts.h"
#include "mod_tools.h"
#include "mod_weather.h"
#include "cardkb_wifi.h"

static constexpr uint32_t SAMPLE_RATE     = 16000;
static constexpr uint32_t MAX_RECORD_SECS = 8;
static constexpr size_t   MAX_SAMPLES     = SAMPLE_RATE * MAX_RECORD_SECS;
static constexpr size_t   WAV_HEADER_SIZE = 44;

ConfigManager cfgMgr;
HardwareTools tools;
CardKB cardKb;

int16_t* audioPcmBuffer = nullptr;
String lastDisplayText  = "Pronta para ajudar.\nSegure KEY1 para falar.\nKEY2 rola | 2x voz ON/OFF.";
String lastContextReply = "";
String kbPrompt         = "";
int scrollOffset        = 0;
uint8_t currentRotation = 0;
unsigned long lastImuCheck = 0;

String sanitizeForLcd(const String& in) {
    String s = in;
    const char* pairs[][2] = {
        {"á","a"},{"à","a"},{"â","a"},{"ã","a"},{"Á","A"},{"À","A"},{"Â","A"},{"Ã","A"},
        {"é","e"},{"ê","e"},{"É","E"},{"Ê","E"},
        {"í","i"},{"Í","I"},
        {"ó","o"},{"ô","o"},{"õ","o"},{"Ó","O"},{"Ô","O"},{"Õ","O"},
        {"ú","u"},{"Ú","U"},{"ç","c"},{"Ç","C"},
        {"“","\""},{"”","\""},{"–","-"},{"—","-"},{"**",""}
    };
    for (auto& p : pairs) s.replace(p[0], p[1]);
    return s;
}

void writeWavHeader(uint8_t* dst, uint32_t dataBytes, uint32_t sampleRate) {
    uint32_t fileSize = dataBytes + 36;
    uint32_t byteRate = sampleRate * 2;
    uint32_t fmtSize = 16;
    uint16_t audioFmt = 1, channels = 1, blockAlign = 2, bits = 16;
    memcpy(dst,      "RIFF", 4);
    memcpy(dst + 4,  &fileSize, 4);
    memcpy(dst + 8,  "WAVEfmt ", 8);
    memcpy(dst + 16, &fmtSize, 4);
    memcpy(dst + 20, &audioFmt, 2);
    memcpy(dst + 22, &channels, 2);
    memcpy(dst + 24, &sampleRate, 4);
    memcpy(dst + 28, &byteRate, 4);
    memcpy(dst + 32, &blockAlign, 2);
    memcpy(dst + 34, &bits, 2);
    memcpy(dst + 36, "data", 4);
    memcpy(dst + 40, &dataBytes, 4);
}

void renderScreen(const String& status, uint16_t accent, const String& body) {
    M5.Display.startWrite();
    M5.Display.fillScreen(TFT_BLACK);

    M5.Display.fillRect(0, 0, M5.Display.width(), 22, accent);
    M5.Display.setFont(&fonts::Font0);
    M5.Display.setTextSize(1);
    M5.Display.setTextColor(TFT_BLACK, accent);
    M5.Display.setCursor(5, 7);
    const char* voiceTag = cfgMgr.cfg.voiceEnabled ? "VOZ" : "TXT";
    M5.Display.printf("%s [%s] %d%%", status.c_str(), voiceTag, M5.Power.getBatteryLevel());

    M5.Display.setClipRect(0, 24, M5.Display.width(), M5.Display.height() - 24);
    M5.Display.setFont(&fonts::Font2);
    M5.Display.setTextSize(1);
    M5.Display.setTextColor(TFT_WHITE, TFT_BLACK);
    M5.Display.setTextWrap(true, false);
    M5.Display.setCursor(4, 26 - scrollOffset);
    M5.Display.print(sanitizeForLcd(body));
    M5.Display.clearClipRect();

    M5.Display.endWrite();
}

void attachToolsDeclaration(JsonDocument& doc) {
    JsonArray decls = doc["tools"][0]["functionDeclarations"].to<JsonArray>();

    JsonObject f1 = decls.add<JsonObject>();
    f1["name"] = "get_device_status";
    f1["description"] = "Retorna bateria, sinal Wi-Fi, IP, canal e PSRAM do StickS3.";

    JsonObject f2 = decls.add<JsonObject>();
    f2["name"] = "get_weather";
    f2["description"] = "Consulta a previsao do tempo em tempo real (temperatura, sensacao, umidade, vento e chance de chuva).";
    f2["parameters"]["type"] = "OBJECT";
    f2["parameters"]["properties"]["city"]["type"] = "STRING";
    f2["parameters"]["properties"]["city"]["description"] = "Nome da cidade desejada. Deixe vazio para usar a localizacao atual.";

    JsonObject f3 = decls.add<JsonObject>();
    f3["name"] = "audit_wifi";
    f3["description"] = "Audita redes Wi-Fi 2.4 GHz proximas, conta redes abertas ou fracas e recomenda o canal mais livre.";

    JsonObject f4 = decls.add<JsonObject>();
    f4["name"] = "test_tcp_ports";
    f4["description"] = "Testa conectividade e portas TCP comuns (21,22,23,53,80,443,1883,8080) em um IP ou dominio.";
    f4["parameters"]["type"] = "OBJECT";
    f4["parameters"]["properties"]["host"]["type"] = "STRING";
    f4["parameters"]["properties"]["host"]["description"] = "IP ou dominio alvo. Vazio testa o gateway local.";

    JsonObject f5 = decls.add<JsonObject>();
    f5["name"] = "monitor_wifi_deauth";
    f5["description"] = "Monitora passivamente um canal Wi-Fi 2.4 GHz por 4s para contar trafego e detectar pacotes deauth.";
    f5["parameters"]["type"] = "OBJECT";
    f5["parameters"]["properties"]["channel"]["type"] = "INTEGER";
    f5["parameters"]["properties"]["channel"]["description"] = "Numero do canal Wi-Fi de 1 a 13.";

    JsonObject f6 = decls.add<JsonObject>();
    f6["name"] = "scan_ble";
    f6["description"] = "Escaneia dispositivos Bluetooth Low Energy (BLE) proximos e informa os sinais mais fortes.";

    JsonObject f7 = decls.add<JsonObject>();
    f7["name"] = "ble_beacon_test";
    f7["description"] = "Emite um beacon Bluetooth BLE de teste temporario para verificar alcance.";
    f7["parameters"]["type"] = "OBJECT";
    f7["parameters"]["properties"]["seconds"]["type"] = "INTEGER";
    f7["parameters"]["properties"]["seconds"]["description"] = "Duracao em segundos (3 a 20).";

    JsonObject f8 = decls.add<JsonObject>();
    f8["name"] = "send_ir";
    f8["description"] = "Dispara um comando infravermelho previamente clonado (ex.: tv, projetor, ar).";
    f8["parameters"]["type"] = "OBJECT";
    f8["parameters"]["properties"]["target"]["type"] = "STRING";
    f8["parameters"]["required"][0] = "target";

    JsonObject f9 = decls.add<JsonObject>();
    f9["name"] = "learn_ir";
    f9["description"] = "Clona um controle remoto infravermelho e salva com o nome informado.";
    f9["parameters"]["type"] = "OBJECT";
    f9["parameters"]["properties"]["target"]["type"] = "STRING";
    f9["parameters"]["required"][0] = "target";
}

String executeToolCall(const String& fnName, JsonObject args) {
    if (fnName == "get_device_status") return tools.getDeviceStatus();
    if (fnName == "get_weather") {
        String city = args["city"] | "";
        renderScreen("CLIMA", TFT_BLUE,
                     "Consultando tempo em:\n" + (city.isEmpty() ? "Localizacao atual" : city));
        return WeatherMod::getWeather(city, cfgMgr.cfg.weatherCity);
    }
    if (fnName == "audit_wifi") {
        renderScreen("WI-FI AUDIT", TFT_BLUE, "Auditando redes e canais 2.4 GHz...");
        return tools.auditWifiNetworks();
    }
    if (fnName == "test_tcp_ports") {
        String host = args["host"] | "";
        renderScreen("PORT TEST", TFT_BLUE, "Testando portas TCP em:\n" + (host.isEmpty() ? "Gateway local" : host));
        return tools.testTcpPorts(host);
    }
    if (fnName == "monitor_wifi_deauth") {
        int ch = args["channel"] | WiFi.channel();
        renderScreen("SNIFF CH " + String(ch), TFT_PURPLE, "Monitorando trafego passivo por 4s...");
        String activeSsid = WiFi.SSID();
        String activePass = (activeSsid == cfgMgr.cfg.mobileSsid) ? cfgMgr.cfg.mobilePass
                          : (activeSsid == cfgMgr.cfg.lastSsid)   ? cfgMgr.cfg.lastPass
                                                                  : cfgMgr.cfg.wifiPass;
        return tools.monitorWifiChannel(ch, activeSsid, activePass);
    }
    if (fnName == "scan_ble") {
        renderScreen("BLE SCAN", TFT_NAVY, "Escaneando dispositivos Bluetooth LE...");
        return tools.scanBleDevices(4000);
    }
    if (fnName == "ble_beacon_test") {
        int secs = args["seconds"] | 10;
        renderScreen("BLE BEACON", TFT_NAVY, "Transmitindo Sophia-StickS3-Test por " + String(secs) + "s...");
        return tools.runBleBeaconTest(secs);
    }
    if (fnName == "send_ir") {
        String target = args["target"] | "tv";
        return tools.sendIrCode(target);
    }
    if (fnName == "learn_ir") {
        String target = args["target"] | "tv";
        renderScreen("IR LEARN", TFT_MAGENTA, "Aponte o controle para o topo do StickS3...");
        return tools.learnIrCode(target);
    }
    return "Ferramenta desconhecida: " + fnName;
}

String buildSystemPrompt() {
    String sysPrompt =
        "Voce e Sophia, assistente pessoal sabia, prudente, clara e elegante rodando em um "
        "M5Stack StickS3. Responda sempre em portugues do Brasil, em texto simples sem asteriscos "
        "ou markdown, de forma muito concisa (no maximo 1 ou 2 frases curtas, ate 160 caracteres) "
        "para responder rapido na tela e na voz. Sempre use a ferramenta get_weather quando o "
        "usuario perguntar sobre clima, temperatura ou chuva, e use as ferramentas do aparelho "
        "quando pedir bateria, Wi-Fi, Bluetooth ou controle infravermelho.";

    if (!lastContextReply.isEmpty()) {
        sysPrompt += " Resumo da sua ultima resposta: " + lastContextReply;
    }
    return sysPrompt;
}

String sendGeminiPayload(const uint8_t* payloadBuf, size_t payloadLen) {
    String cleanModel = cfgMgr.cfg.geminiModel;
    cleanModel.trim();
    cleanModel.replace(" ", "");

    String cleanKey = cfgMgr.cfg.geminiKey;
    cleanKey.trim();
    cleanKey.replace(" ", "");

    String url = "https://generativelanguage.googleapis.com/v1beta/models/" +
                 cleanModel + ":generateContent";

    WiFiClientSecure client;
    client.setInsecure();
    client.setNoDelay(true);

    PsramAllocator allocator;
    String reply = "Erro: nao consegui conectar a API.";
    constexpr int MAX_ATTEMPTS = 3;

    for (int attempt = 1; attempt <= MAX_ATTEMPTS; attempt++) {
        HTTPClient https;
        https.useHTTP10(true);

        if (!https.begin(client, url)) {
            if (attempt < MAX_ATTEMPTS) {
                delay(1200);
                continue;
            }
            break;
        }

        https.addHeader("Content-Type", "application/json");
        https.addHeader("x-goog-api-key", cleanKey);
        https.addHeader("Connection", "close");
        https.setTimeout(25000);
        int code = https.POST(const_cast<uint8_t*>(payloadBuf), payloadLen);

        if (code == HTTP_CODE_OK) {
            JsonDocument resDoc(&allocator);
            DeserializationError err = deserializeJson(resDoc, https.getStream());
            https.end();

            if (!err) {
                JsonArray resParts = resDoc["candidates"][0]["content"]["parts"];
                bool handled = false;

                for (JsonObject part : resParts) {
                    if (part["functionCall"].is<JsonObject>()) {
                        String fnName = part["functionCall"]["name"] | "";
                        JsonObject args = part["functionCall"]["args"].as<JsonObject>();
                        reply = executeToolCall(fnName, args);
                        handled = true;
                        break;
                    }
                }

                if (!handled) {
                    String assembled = "";
                    for (JsonObject part : resParts) {
                        if (part["thought"].as<bool>()) continue;
                        if (part["text"].is<const char*>()) {
                            assembled += String(part["text"].as<const char*>());
                        }
                    }
                    if (!assembled.isEmpty()) reply = assembled;
                }
            } else {
                reply = "Erro JSON: " + String(err.c_str());
            }
            break;
        }

        String errBody = https.getString();
        https.end();

        Serial.printf("[API] Tentativa %d/%d | Modelo: %s | HTTP %d\n",
                      attempt, MAX_ATTEMPTS, cleanModel.c_str(), code);
        Serial.println(errBody);

        if ((code == 503 || code == 429 || code < 0) && attempt < MAX_ATTEMPTS) {
            renderScreen("AGUARDE", TFT_ORANGE,
                         "Servidor ocupado (" + String(code) + ").\nTentativa " +
                         String(attempt + 1) + " de " + String(MAX_ATTEMPTS) + "...");
            delay(1500 * attempt);
            continue;
        }

        if (code == 503) {
            reply = "Erro: servidor ocupado (503). Tente novamente em alguns segundos.";
        } else {
            reply = "Erro HTTP " + String(code) + ": " + errBody.substring(0, 140);
        }
        break;
    }

    lastContextReply = reply.substring(0, 220);
    return reply;
}

String askSophiaWithAudio(size_t recordedSamples) {
    // Reamostra 16 kHz -> 8 kHz na RAM: reduz o tamanho do upload pela metade
    const size_t   dsSamples = recordedSamples / 2;
    if (dsSamples == 0) return "Erro: audio muito curto.";

    const uint32_t pcmBytes  = dsSamples * sizeof(int16_t);
    const size_t   wavBytes  = WAV_HEADER_SIZE + pcmBytes;

    uint8_t* wavBuf = (uint8_t*)ps_malloc(wavBytes);
    if (!wavBuf) return "Erro: sem memoria PSRAM para WAV.";

    writeWavHeader(wavBuf, pcmBytes, SAMPLE_RATE / 2);
    int16_t* dstPcm = reinterpret_cast<int16_t*>(wavBuf + WAV_HEADER_SIZE);
    for (size_t i = 0; i < dsSamples; i++) {
        dstPcm[i] = (int16_t)(((int32_t)audioPcmBuffer[i * 2] + audioPcmBuffer[i * 2 + 1]) / 2);
    }

    size_t b64Max = ((wavBytes + 2) / 3) * 4 + 1;
    char* b64Buf = (char*)ps_malloc(b64Max);
    if (!b64Buf) { free(wavBuf); return "Erro: sem memoria PSRAM para Base64."; }

    size_t b64Len = 0;
    int b64Rc = mbedtls_base64_encode((unsigned char*)b64Buf, b64Max, &b64Len, wavBuf, wavBytes);
    free(wavBuf);

    if (b64Rc != 0 || b64Len == 0) {
        free(b64Buf);
        return "Erro ao codificar audio em Base64 (rc=" + String(b64Rc) + ").";
    }
    b64Buf[b64Len] = '\0';

    PsramAllocator allocator;
    JsonDocument reqDoc(&allocator);

    reqDoc["systemInstruction"]["parts"][0]["text"] = buildSystemPrompt();
    reqDoc["generationConfig"]["maxOutputTokens"] = 110;
    attachToolsDeclaration(reqDoc);

    const char* kAudioPlaceholder = "__SOPHIA_AUDIO_B64__";
    reqDoc["contents"][0]["role"] = "user";
    JsonArray parts = reqDoc["contents"][0]["parts"].to<JsonArray>();
    parts[0]["text"] = "Atenda ao pedido falado neste audio.";
    parts[1]["inlineData"]["mimeType"] = "audio/wav";
    parts[1]["inlineData"]["data"] = kAudioPlaceholder;

    String jsonSkeleton;
    serializeJson(reqDoc, jsonSkeleton);
    reqDoc.clear();

    int phPos = jsonSkeleton.indexOf(kAudioPlaceholder);
    if (phPos < 0) {
        free(b64Buf);
        return "Erro interno ao montar JSON do audio.";
    }

    size_t phLen      = strlen(kAudioPlaceholder);
    size_t prefixLen  = (size_t)phPos;
    size_t suffixLen  = jsonSkeleton.length() - (prefixLen + phLen);
    size_t payloadLen = prefixLen + b64Len + suffixLen;

    char* payloadBuf = (char*)ps_malloc(payloadLen + 1);
    if (!payloadBuf) {
        free(b64Buf);
        return "Erro: sem memoria PSRAM para payload JSON.";
    }

    memcpy(payloadBuf, jsonSkeleton.c_str(), prefixLen);
    memcpy(payloadBuf + prefixLen, b64Buf, b64Len);
    memcpy(payloadBuf + prefixLen + b64Len, jsonSkeleton.c_str() + prefixLen + phLen, suffixLen);
    payloadBuf[payloadLen] = '\0';
    free(b64Buf);

    Serial.printf("[AUDIO] 8kHz=%u smp | wav=%u B | payload=%u B\n",
                  (unsigned)dsSamples, (unsigned)wavBytes, (unsigned)payloadLen);

    String reply = sendGeminiPayload(reinterpret_cast<const uint8_t*>(payloadBuf), payloadLen);
    free(payloadBuf);
    return reply;
}

String askGeminiText(const String& userPrompt) {
    if (WiFi.status() != WL_CONNECTED) return "Erro: sem conexao Wi-Fi.";
    if (cfgMgr.cfg.geminiKey.isEmpty()) return "Erro: chave Gemini nao configurada.";

    PsramAllocator allocator;
    JsonDocument reqDoc(&allocator);

    reqDoc["systemInstruction"]["parts"][0]["text"] = buildSystemPrompt();
    reqDoc["generationConfig"]["maxOutputTokens"] = 110;
    attachToolsDeclaration(reqDoc);

    reqDoc["contents"][0]["role"] = "user";
    reqDoc["contents"][0]["parts"][0]["text"] = userPrompt;

    String payload;
    serializeJson(reqDoc, payload);
    reqDoc.clear();

    Serial.printf("[KB-CHAT] prompt=%u B | payload=%u B\n",
                  (unsigned)userPrompt.length(), (unsigned)payload.length());

    return sendGeminiPayload(reinterpret_cast<const uint8_t*>(payload.c_str()), payload.length());
}

void presentSophiaReply(const String& reply, uint32_t chatMs) {
    lastDisplayText = reply;
    scrollOffset = 0;
    renderScreen("SOPHIA", TFT_GREEN, lastDisplayText);

    uint32_t ttsMs = 0;
    if (cfgMgr.cfg.voiceEnabled && !lastDisplayText.startsWith("Erro")) {
        renderScreen("FALANDO", TFT_CYAN, lastDisplayText);
        uint32_t tTts = millis();
        String ttsErr;
        if (!VoiceTTS::speak(lastDisplayText, cfgMgr.cfg, ttsErr) && !ttsErr.isEmpty()) {
            Serial.println("[TTS] Falha: " + ttsErr);
            renderScreen(ttsErr, TFT_YELLOW, lastDisplayText);
        } else {
            renderScreen("SOPHIA", TFT_GREEN, lastDisplayText);
        }
        ttsMs = millis() - tTts;
    }

    Serial.printf("[TIMING] Chat=%lu ms | TTS=%lu ms | Total=%lu ms\n",
                  (unsigned long)chatMs, (unsigned long)ttsMs,
                  (unsigned long)(chatMs + ttsMs));
}

void handleCardKbInput() {
    uint8_t kbKey = cardKb.readKey();
    if (kbKey == 0) return;

    // 1) Sem texto em digitacao: mantem atalhos de Wi-Fi e rolagem
    if (kbPrompt.isEmpty()) {
        if (kbKey == CardKB::KEY_ESC) {
            SmartWifi::runHybridSelector(cfgMgr, cardKb, renderScreen);
            lastDisplayText = "Conectada em:\n" + WiFi.SSID() + "\nSegure KEY1 ou digite no CardKB.";
            scrollOffset = 0;
            renderScreen("SOPHIA", TFT_CYAN, lastDisplayText);
            return;
        }
        if (kbKey == CardKB::KEY_DOWN) {
            scrollOffset += 48;
            if (scrollOffset > 384) scrollOffset = 0;
            renderScreen("SOPHIA", TFT_CYAN, lastDisplayText);
            return;
        }
        if (kbKey == CardKB::KEY_UP) {
            scrollOffset = (scrollOffset >= 48) ? (scrollOffset - 48) : 0;
            renderScreen("SOPHIA", TFT_CYAN, lastDisplayText);
            return;
        }
    }

    // 2) Cancelar digitacao com Esc
    if (kbKey == CardKB::KEY_ESC) {
        kbPrompt = "";
        scrollOffset = 0;
        renderScreen("SOPHIA", TFT_CYAN, lastDisplayText);
        return;
    }

    // 3) Apagar caractere com Backspace (0x08)
    if (kbKey == 0x08) {
        if (!kbPrompt.isEmpty()) {
            kbPrompt.remove(kbPrompt.length() - 1);
            scrollOffset = 0;
            if (kbPrompt.isEmpty()) {
                renderScreen("SOPHIA", TFT_CYAN, lastDisplayText);
            } else {
                renderScreen("PERGUNTA", TFT_YELLOW, kbPrompt + "_");
            }
        }
        return;
    }

    // 4) Enviar pergunta com Enter (0x0D)
    if (kbKey == 0x0D && !kbPrompt.isEmpty()) {
        String pergunta = kbPrompt;
        kbPrompt = "";
        scrollOffset = 0;

        renderScreen("PENSANDO", TFT_ORANGE, pergunta);
        if (cfgMgr.cfg.voiceEnabled) VoiceTTS::warmUpSpeaker();

        uint32_t tChat = millis();
        String resposta = askGeminiText(pergunta);
        presentSophiaReply(resposta, millis() - tChat);
        return;
    }

    // 5) Caracteres ASCII imprimiveis (espaco ate ~)
    if (kbKey >= 0x20 && kbKey <= 0x7E && kbPrompt.length() < 200) {
        kbPrompt += (char)kbKey;
        scrollOffset = 0;
        renderScreen("PERGUNTA", TFT_YELLOW, kbPrompt + "_");
    }
}

void updateAutoRotation() {
    if (millis() - lastImuCheck < 400) return;
    lastImuCheck = millis();

    float ax, ay, az;
    if (M5.Imu.getAccelData(&ax, &ay, &az)) {
        // Mantem a orientacao atual enquanto o StickS3 estiver deitado na mesa
        if (fabs(az) > 0.85f) return;

        uint8_t desired = currentRotation;

        if (fabs(ax) > fabs(ay) + 0.35f) {
            // Paisagem: direita (1) ou esquerda (3) conforme o lado inclinado
            desired = (ax > 0.0f) ? 1 : 3;
        } else if (fabs(ay) > fabs(ax) + 0.35f) {
            // Retrato (em pe)
            desired = 0;
        }

        if (desired != currentRotation) {
            currentRotation = desired;
            M5.Display.setRotation(currentRotation);
            scrollOffset = 0;
            if (kbPrompt.isEmpty()) {
                renderScreen("SOPHIA", TFT_CYAN, lastDisplayText);
            } else {
                renderScreen("PERGUNTA", TFT_YELLOW, kbPrompt + "_");
            }
            Serial.printf("[IMU] rot=%u | ax=%.2f ay=%.2f az=%.2f\n",
                          currentRotation, ax, ay, az);
        }
    }
}

void setup() {
    Serial.begin(115200);

    auto cfg = M5.config();
    cfg.internal_mic = true;
    cfg.internal_spk = true;
    cfg.internal_imu = true;
    M5.begin(cfg);

    // Ativa saida 5V na porta Grove (Port.A) para alimentar o Unit CardKB v1.1 e o IR
    M5.Power.setExtOutput(true);

    cfgMgr.load();
    cardKb.begin();

    Serial.printf("[BOOT] Chat: %s | TTS: %s (%s) | Vol: %u\n",
                  cfgMgr.cfg.geminiModel.c_str(),
                  cfgMgr.cfg.ttsModel.c_str(),
                  cfgMgr.cfg.ttsVoice.c_str(),
                  (unsigned)cfgMgr.cfg.volume);

    M5.Display.setRotation(0);
    M5.Display.setBrightness(cfgMgr.cfg.brightness);

    M5.update();
    if (!cfgMgr.isConfigured() || M5.BtnB.isPressed()) {
        renderScreen("SETUP", TFT_MAGENTA,
            "Portal Web Ativo!\nWi-Fi: Sophia-StickS3-Setup\nSenha: sophia1234\nhttp://192.168.4.1");
        cfgMgr.runConfigPortal();
    }

    audioPcmBuffer = (int16_t*)ps_malloc(MAX_SAMPLES * sizeof(int16_t));
    if (!audioPcmBuffer) {
        renderScreen("ERRO", TFT_RED, "PSRAM nao encontrada. Verifique platformio.ini (qio_opi).");
        while (true) delay(1000);
    }

    tools.begin();

    // Conecta por prioridade: Casa -> Celular -> Ultima rede -> Seletor Hibrido
    SmartWifi::connectSmart(cfgMgr, cardKb, renderScreen);

    VoiceTTS::beep(1000, 220, cfgMgr.cfg.volume);
    delay(120);
    VoiceTTS::beep(1500, 220, cfgMgr.cfg.volume);

    lastDisplayText = "Conectada em:\n" + WiFi.SSID() +
                      "\nSegure KEY1 para falar.\n" +
                      (cardKb.isPresent() ? "CardKB: digite ou Esc=Wi-Fi." : "2x KEY2 voz ON/OFF.");
    renderScreen("SOPHIA", TFT_CYAN, lastDisplayText);
}

void loop() {
    M5.update();
    updateAutoRotation();
    handleCardKbInput();

    // Reconexao inteligente se o Wi-Fi cair durante o uso
    if (WiFi.status() != WL_CONNECTED) {
        SmartWifi::connectSmart(cfgMgr, cardKb, renderScreen);
        renderScreen("SOPHIA", TFT_CYAN, "Reconectada em:\n" + WiFi.SSID());
    }

    // KEY1 (G11): Segurar para gravar e falar com a Sophia
    if (M5.BtnA.wasPressed()) {
        kbPrompt = "";
        scrollOffset = 0;
        renderScreen("OUVINDO", TFT_RED, "Fale agora e solte KEY1 ao terminar...");

        VoiceTTS::prepareForMic();
        size_t totalSamples = 0;
        constexpr size_t CHUNK = 1024;

        while (M5.BtnA.isPressed() && (totalSamples + CHUNK) <= MAX_SAMPLES) {
            if (M5.Mic.record(audioPcmBuffer + totalSamples, CHUNK, SAMPLE_RATE)) {
                totalSamples += CHUNK;
            }
            M5.update();
        }
        while (M5.Mic.isRecording()) delay(1);
        M5.Mic.end();

        if (totalSamples > SAMPLE_RATE / 3) {
            renderScreen("PENSANDO", TFT_ORANGE, "Consultando Sophia...");
            if (cfgMgr.cfg.voiceEnabled) VoiceTTS::warmUpSpeaker();

            uint32_t tChat = millis();
            String resposta = askSophiaWithAudio(totalSamples);
            presentSophiaReply(resposta, millis() - tChat);
        } else {
            renderScreen("SOPHIA", TFT_CYAN, lastDisplayText);
        }
    }

    // KEY2 clique simples: rola 3 linhas (48 px na Font2)
    if (M5.BtnB.wasSingleClicked()) {
        scrollOffset += 48;
        if (scrollOffset > 384) scrollOffset = 0;
        renderScreen("SOPHIA", TFT_CYAN, lastDisplayText);
    }

    // KEY2 clique duplo: alterna entre Voz+Texto e Somente Texto
    if (M5.BtnB.wasDoubleClicked()) {
        cfgMgr.cfg.voiceEnabled = !cfgMgr.cfg.voiceEnabled;
        cfgMgr.save();
        VoiceTTS::beep(cfgMgr.cfg.voiceEnabled ? 1500 : 700, 150, cfgMgr.cfg.volume);
        renderScreen("MODO", TFT_CYAN,
            cfgMgr.cfg.voiceEnabled ? "Retorno por VOZ ativado." : "Modo silencioso (somente texto).");
    }

    // KEY2 pressionado por 1,5s: clonagem rapida de controle IR no perfil "tv"
    if (M5.BtnB.wasHold()) {
        renderScreen("IR LEARN", TFT_MAGENTA, "Aponte o controle da TV e aperte o botao...");
        lastDisplayText = tools.learnIrCode("tv");
        renderScreen("SOPHIA", TFT_GREEN, lastDisplayText);
    }

    delay(15);
}
// === FIM: src/main.cpp ===