// === INICIO: include/voice_tts.h ===
#pragma once

#include <Arduino.h>
#include <M5Unified.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "mbedtls/base64.h"
#include "config_manager.h"

namespace VoiceTTS {

inline bool& speakerWarmedFlag() {
    static bool warmed = false;
    return warmed;
}

// Aquece o codec ES8311 e destrava o anti-pop do AW8737 de forma rapida
inline void warmUpSpeaker() {
    if (M5.Mic.isRunning()) {
        M5.Mic.end();
        delay(25);
    }
    if (!M5.Speaker.isRunning()) {
        M5.Speaker.begin();
        speakerWarmedFlag() = false;
    }
    if (!speakerWarmedFlag()) {
        M5.Speaker.setVolume(1);
        M5.Speaker.tone(1000, 120);
        delay(150);
        while (M5.Speaker.isPlaying()) delay(5);
        speakerWarmedFlag() = true;
    }
}

inline void prepareForMic() {
    if (M5.Speaker.isRunning()) {
        M5.Speaker.end();
    }
    speakerWarmedFlag() = false;
    delay(25);
    M5.Mic.begin();
}

inline void beep(uint16_t freq, uint16_t ms, uint8_t vol = 255) {
    warmUpSpeaker();
    M5.Speaker.setVolume(vol);
    M5.Speaker.setAllChannelVolume(255);
    M5.Speaker.tone(freq, ms);
    delay(ms + 40);
    while (M5.Speaker.isPlaying()) delay(5);
}

// Normaliza e amplifica o PCM 16-bit na PSRAM com limitador suave para o mini alto-falante
inline void amplifyPcmInPlace(int16_t* samples, size_t count, float extraGain = 1.8f) {
    if (!samples || count == 0) return;

    int32_t peak = 0;
    for (size_t i = 0; i < count; i++) {
        int32_t v = abs((int32_t)samples[i]);
        if (v > peak) peak = v;
    }
    if (peak < 200) return;

    float normGain  = 31000.0f / (float)peak;
    float totalGain = normGain * extraGain;
    if (totalGain > 5.5f) totalGain = 5.5f;

    for (size_t i = 0; i < count; i++) {
        float x = (float)samples[i] * totalGain;
        if (x > 25000.0f) {
            x = 25000.0f + (x - 25000.0f) * 0.22f;
        } else if (x < -25000.0f) {
            x = -25000.0f + (x + 25000.0f) * 0.22f;
        }
        if (x > 32700.0f)  x = 32700.0f;
        if (x < -32700.0f) x = -32700.0f;
        samples[i] = (int16_t)x;
    }
}

// Limita o texto falado sem cortar palavras ao meio para acelerar a geracao do audio
inline String truncateForSpeech(const String& in, size_t maxChars = 220) {
    String s = in;
    s.trim();
    if (s.length() <= maxChars) return s;

    String cut = s.substring(0, maxChars);
    int lastPunct = max(cut.lastIndexOf('.'), max(cut.lastIndexOf('!'), cut.lastIndexOf('?')));
    if (lastPunct > (int)(maxChars / 2)) {
        return cut.substring(0, lastPunct + 1);
    }
    int lastSpace = cut.lastIndexOf(' ');
    if (lastSpace > (int)(maxChars / 2)) {
        return cut.substring(0, lastSpace);
    }
    return cut;
}

inline bool extractJsonString(const char* scope, const char* key,
                              const char*& outStart, size_t& outLen) {
    if (!scope || !key) return false;
    String pattern = "\"" + String(key) + "\"";
    const char* p = strstr(scope, pattern.c_str());
    if (!p) return false;
    p += pattern.length();
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') return false;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != '"') return false;
    p++;
    const char* end = strchr(p, '"');
    if (!end) return false;
    outStart = p;
    outLen = (size_t)(end - p);
    return outLen > 0;
}

inline char* readHttpBodyToPsram(HTTPClient& https, size_t& outLen) {
    outLen = 0;
    auto* stream = https.getStreamPtr();
    if (!stream) return nullptr;

    int remaining = https.getSize();
    constexpr size_t MAX_RESP = 3 * 1024 * 1024;
    size_t cap = (remaining > 0) ? ((size_t)remaining + 64) : (384 * 1024);
    if (cap > MAX_RESP) cap = MAX_RESP;

    char* buf = (char*)ps_malloc(cap);
    if (!buf) return nullptr;

    uint32_t lastDataMs = millis();
    while (remaining > 0 || remaining == -1) {
        size_t avail = stream->available();
        if (avail > 0) {
            if (avail > 4096) avail = 4096;
            if (outLen + avail + 1 > cap) {
                size_t newCap = cap * 2;
                if (newCap < outLen + avail + 1) newCap = outLen + avail + 1;
                if (newCap > MAX_RESP) {
                    if (cap <= outLen + 1) break;
                    avail = cap - outLen - 1;
                } else {
                    char* grown = (char*)ps_realloc(buf, newCap);
                    if (!grown) break;
                    buf = grown;
                    cap = newCap;
                }
            }
            int rd = stream->readBytes(buf + outLen, avail);
            if (rd > 0) {
                outLen += (size_t)rd;
                if (remaining > 0) remaining -= rd;
                lastDataMs = millis();
            }
        } else {
            if (!https.connected()) break;
            uint32_t idleLimit = (outLen > 0) ? 3500 : 12000;
            if (millis() - lastDataMs > idleLimit) break;
            delay(1);
        }
    }
    buf[outLen] = '\0';
    return buf;
}

inline uint32_t parseSampleRateFromMime(const String& mime) {
    int idx = mime.indexOf("rate=");
    if (idx >= 0) {
        int r = mime.substring(idx + 5).toInt();
        if (r >= 8000 && r <= 48000) return (uint32_t)r;
    }
    return 24000;
}

inline bool speak(const String& text, const SophiaConfig& cfg, String& errOut) {
    errOut = "";
    if (!cfg.voiceEnabled || text.isEmpty()) return false;

    String cleanText = truncateForSpeech(text, 220);
    if (cleanText.isEmpty()) return false;

    const bool useCloudTts = !cfg.ttsKey.isEmpty();

    String apiKey = useCloudTts ? cfg.ttsKey : cfg.geminiKey;
    apiKey.trim();
    apiKey.replace(" ", "");
    if (apiKey.isEmpty()) {
        errOut = "Sem chave de API para TTS.";
        return false;
    }

    String voiceName = cfg.ttsVoice;
    voiceName.trim();
    if (voiceName.isEmpty()) {
        voiceName = useCloudTts ? "pt-BR-Neural2-C" : "Kore";
    }

    String ttsModel = cfg.ttsModel;
    ttsModel.trim();
    ttsModel.replace(" ", "");
    if (ttsModel.isEmpty()) ttsModel = "gemini-3.8-flash-lite-tts";

    PsramAllocator allocator;
    JsonDocument reqDoc(&allocator);
    String url;

    if (useCloudTts) {
        reqDoc["input"]["text"] = cleanText;
        reqDoc["voice"]["languageCode"] = "pt-BR";
        reqDoc["voice"]["name"] = voiceName;
        reqDoc["audioConfig"]["audioEncoding"] = "LINEAR16";
        reqDoc["audioConfig"]["sampleRateHertz"] = 16000;
        url = "https://texttospeech.googleapis.com/v1/text:synthesize";
    } else {
        reqDoc["contents"][0]["role"] = "user";
        reqDoc["contents"][0]["parts"][0]["text"] = cleanText;
        reqDoc["generationConfig"]["responseModalities"][0] = "AUDIO";
        reqDoc["generationConfig"]["speechConfig"]["voiceConfig"]["prebuiltVoiceConfig"]["voiceName"] = voiceName;
        url = "https://generativelanguage.googleapis.com/v1beta/models/" +
              ttsModel + ":generateContent";
    }

    String payload;
    serializeJson(reqDoc, payload);
    reqDoc.clear();

    WiFiClientSecure client;
    client.setInsecure();
    client.setNoDelay(true);

    constexpr int MAX_TTS_ATTEMPTS = 2;
    for (int attempt = 1; attempt <= MAX_TTS_ATTEMPTS; attempt++) {
        HTTPClient https;
        https.useHTTP10(true);

        if (!https.begin(client, url)) {
            errOut = "Falha de conexao TTS.";
            if (attempt < MAX_TTS_ATTEMPTS) { delay(800); continue; }
            return false;
        }

        https.addHeader("Content-Type", "application/json");
        https.addHeader("x-goog-api-key", apiKey);
        https.addHeader("Connection", "close");
        https.setTimeout(25000);

        int code = https.POST(payload);
        if (code != HTTP_CODE_OK) {
            String errBody = https.getString();
            https.end();
            Serial.printf("[TTS] Tentativa %d/%d | HTTP %d | %s\n",
                          attempt, MAX_TTS_ATTEMPTS, code, errBody.c_str());
            if ((code == 503 || code == 429 || code < 0) && attempt < MAX_TTS_ATTEMPTS) {
                delay(1200);
                continue;
            }
            errOut = "TTS HTTP " + String(code);
            return false;
        }

        size_t respLen = 0;
        char* respBuf = readHttpBodyToPsram(https, respLen);
        https.end();

        if (!respBuf || respLen == 0) {
            if (respBuf) free(respBuf);
            errOut = "Resposta TTS vazia.";
            return false;
        }

        const char* b64Start = nullptr;
        size_t b64Len = 0;
        String mimeType = useCloudTts ? "audio/wav" : "audio/L16;codec=pcm;rate=24000";

        if (useCloudTts) {
            extractJsonString(respBuf, "audioContent", b64Start, b64Len);
        } else {
            const char* inlinePos = strstr(respBuf, "\"inlineData\"");
            if (!inlinePos) inlinePos = respBuf;

            const char* mimeStart = nullptr;
            size_t mimeLen = 0;
            if (extractJsonString(inlinePos, "mimeType", mimeStart, mimeLen)) {
                mimeType = "";
                mimeType.reserve(mimeLen + 1);
                for (size_t i = 0; i < mimeLen; i++) mimeType += mimeStart[i];
            }
            extractJsonString(inlinePos, "data", b64Start, b64Len);
        }

        if (!b64Start || b64Len < 32) {
            Serial.printf("[TTS] Audio nao encontrado na resposta (%u B)\n", (unsigned)respLen);
            free(respBuf);
            errOut = "Audio ausente no JSON TTS.";
            return false;
        }

        size_t maxAudio = (b64Len * 3) / 4 + 32;
        uint8_t* audioBuf = (uint8_t*)ps_malloc(maxAudio);
        if (!audioBuf) {
            free(respBuf);
            errOut = "Sem PSRAM para decodificar voz.";
            return false;
        }

        size_t decodedLen = 0;
        int decRc = mbedtls_base64_decode(audioBuf, maxAudio, &decodedLen,
                                          (const unsigned char*)b64Start, b64Len);
        free(respBuf);

        if (decRc != 0 || decodedLen < 64) {
            free(audioBuf);
            errOut = "Erro Base64 TTS (" + String(decRc) + ").";
            return false;
        }

        Serial.printf("[TTS] OK | mime=%s | bytes=%u\n", mimeType.c_str(), (unsigned)decodedLen);

        warmUpSpeaker();
        M5.Speaker.setVolume(cfg.volume);
        M5.Speaker.setAllChannelVolume(255);

        if (decodedLen > 44 && memcmp(audioBuf, "RIFF", 4) == 0) {
            amplifyPcmInPlace(reinterpret_cast<int16_t*>(audioBuf + 44),
                              (decodedLen - 44) / sizeof(int16_t), 1.8f);
            M5.Speaker.playWav(audioBuf, decodedLen);
        } else {
            amplifyPcmInPlace(reinterpret_cast<int16_t*>(audioBuf),
                              decodedLen / sizeof(int16_t), 1.8f);
            uint32_t rate = parseSampleRateFromMime(mimeType);
            M5.Speaker.playRaw(reinterpret_cast<const int16_t*>(audioBuf),
                               decodedLen / sizeof(int16_t), rate, false);
        }

        while (M5.Speaker.isPlaying()) {
            M5.update();
            if (M5.BtnB.wasPressed()) {
                M5.Speaker.stop();
                break;
            }
            delay(10);
        }

        free(audioBuf);
        return true;
    }

    return false;
}

} // namespace VoiceTTS
// === FIM: include/voice_tts.h ===