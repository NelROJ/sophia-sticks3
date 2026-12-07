// === INICIO: include/mod_weather.h ===
#pragma once

#include <Arduino.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "config_manager.h"

namespace WeatherMod {

inline String urlEncode(const String& s) {
    String out;
    out.reserve(s.length() * 2);
    const char* hex = "0123456789ABCDEF";
    for (size_t i = 0; i < s.length(); i++) {
        uint8_t c = (uint8_t)s[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char)c;
        } else {
            out += '%';
            out += hex[(c >> 4) & 0x0F];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

inline String wmoCodeToPtBr(int code) {
    if (code == 0) return "ceu limpo";
    if (code == 1) return "predominantemente limpo";
    if (code == 2) return "parcialmente nublado";
    if (code == 3) return "nublado";
    if (code == 45 || code == 48) return "com neblina";
    if (code >= 51 && code <= 55) return "com garoa";
    if (code >= 61 && code <= 65) return "chuvoso";
    if (code >= 66 && code <= 67) return "chuva congelante";
    if (code >= 71 && code <= 77) return "com neve";
    if (code >= 80 && code <= 82) return "com pancadas de chuva";
    if (code >= 95) return "com tempestade";
    return "tempo variavel";
}

// Localizacao automatica por IP (sem precisar de GPS)
inline bool locateByIp(double& lat, double& lon, String& placeLabel) {
    WiFiClient plainClient;
    HTTPClient http;
    http.useHTTP10(true);
    if (!http.begin(plainClient, "http://ip-api.com/json/?fields=status,city,regionName,lat,lon")) {
        return false;
    }
    http.setTimeout(6000);
    int code = http.GET();
    bool ok = false;
    if (code == HTTP_CODE_OK) {
        PsramAllocator allocator;
        JsonDocument doc(&allocator);
        if (!deserializeJson(doc, http.getStream()) &&
            String(doc["status"] | "") == "success") {
            lat = doc["lat"] | 0.0;
            lon = doc["lon"] | 0.0;
            String city = doc["city"] | "";
            String reg  = doc["regionName"] | "";
            placeLabel = city;
            if (!reg.isEmpty()) placeLabel += " (" + reg + ")";
            ok = (lat != 0.0 || lon != 0.0) && !city.isEmpty();
        }
    }
    http.end();
    return ok;
}

// Converte nome de cidade em latitude/longitude via Open-Meteo Geocoding
inline bool geocodeCity(const String& query, double& lat, double& lon, String& placeLabel) {
    String clean = query;
    clean.trim();
    if (clean.isEmpty()) return false;

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient https;
    https.useHTTP10(true);

    String url = "https://geocoding-api.open-meteo.com/v1/search?name=" +
                 urlEncode(clean) + "&count=1&language=pt&format=json";
    if (!https.begin(client, url)) return false;

    https.setTimeout(8000);
    int code = https.GET();
    bool ok = false;
    if (code == HTTP_CODE_OK) {
        PsramAllocator allocator;
        JsonDocument doc(&allocator);
        if (!deserializeJson(doc, https.getStream()) && doc["results"].is<JsonArray>() &&
            doc["results"].size() > 0) {
            JsonObject r0 = doc["results"][0];
            lat = r0["latitude"] | 0.0;
            lon = r0["longitude"] | 0.0;
            String name   = r0["name"] | clean;
            String admin1 = r0["admin1"] | "";
            placeLabel = name;
            if (!admin1.isEmpty()) placeLabel += " (" + admin1 + ")";
            ok = true;
        }
    }
    https.end();
    return ok;
}

inline String getWeather(const String& requestedCity, const String& fallbackCity) {
    double lat = 0.0, lon = 0.0;
    String placeLabel;
    bool located = false;

    String city = requestedCity;
    city.trim();

    if (!city.isEmpty()) {
        located = geocodeCity(city, lat, lon, placeLabel);
    } else {
        located = locateByIp(lat, lon, placeLabel);
        if (!located && !fallbackCity.isEmpty()) {
            located = geocodeCity(fallbackCity, lat, lon, placeLabel);
        }
    }

    if (!located) {
        return "Nao consegui localizar a cidade para consultar a previsao do tempo.";
    }

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient https;
    https.useHTTP10(true);

    String url = "https://api.open-meteo.com/v1/forecast?latitude=" + String(lat, 4) +
                 "&longitude=" + String(lon, 4) +
                 "&current=temperature_2m,relative_humidity_2m,apparent_temperature,weather_code,wind_speed_10m" +
                 "&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max" +
                 "&timezone=auto&forecast_days=2";

    if (!https.begin(client, url)) {
        return "Falha ao conectar no servico de previsao do tempo.";
    }

    https.setTimeout(10000);
    int code = https.GET();
    String out = "Nao foi possivel obter o clima agora (HTTP " + String(code) + ").";

    if (code == HTTP_CODE_OK) {
        PsramAllocator allocator;
        JsonDocument doc(&allocator);
        if (!deserializeJson(doc, https.getStream())) {
            float temp   = doc["current"]["temperature_2m"] | 0.0f;
            float feels  = doc["current"]["apparent_temperature"] | temp;
            int hum      = doc["current"]["relative_humidity_2m"] | 0;
            float wind   = doc["current"]["wind_speed_10m"] | 0.0f;
            int wcode    = doc["current"]["weather_code"] | 0;

            float tMin   = doc["daily"]["temperature_2m_min"][0] | temp;
            float tMax   = doc["daily"]["temperature_2m_max"][0] | temp;
            int rainProb = doc["daily"]["precipitation_probability_max"][0] | 0;

            out = placeLabel + ": " + String(temp, 1) + " C (sensacao " + String(feels, 1) +
                  " C), " + wmoCodeToPtBr(wcode) + ". Umidade " + String(hum) +
                  "%, vento " + String((int)roundf(wind)) + " km/h. Hoje: min " +
                  String((int)roundf(tMin)) + " C, max " + String((int)roundf(tMax)) +
                  " C, chance de chuva " + String(rainProb) + "%.";
        } else {
            out = "Erro ao interpretar os dados de previsao do tempo.";
        }
    }

    https.end();
    return out;
}

} // namespace WeatherMod
// === FIM: include/mod_weather.h ===