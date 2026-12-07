#pragma once

// Opcional: copie este arquivo para "include/secrets.h" e preencha seus dados.
// O arquivo "include/secrets.h" e ignorado pelo Git (.gitignore).
// Se preferir, nao crie o secrets.h e configure tudo pelo Portal Web (192.168.4.1).

#define DEFAULT_WIFI_SSID     ""
#define DEFAULT_WIFI_PASS     ""
#define DEFAULT_MOBILE_SSID   ""
#define DEFAULT_MOBILE_PASS   ""
#define DEFAULT_WEATHER_CITY  "Sao Paulo"

#define DEFAULT_GEMINI_KEY    ""
#define DEFAULT_GEMINI_MODEL  "gemini-3.5-flash-lite"

// Deixe DEFAULT_TTS_KEY vazio para usar a voz nativa do Gemini TTS com a mesma DEFAULT_GEMINI_KEY.
#define DEFAULT_TTS_KEY       ""
// #define DEFAULT_TTS_MODEL  "gemini-3.8-flash-lite-tts"
// #define DEFAULT_TTS_VOICE  "Kore"