#pragma once

namespace StickS3Pins {
    // Display ST7789P3 (135x240)
    constexpr int LCD_MOSI = 39;
    constexpr int LCD_SCK  = 40;
    constexpr int LCD_DC   = 45;
    constexpr int LCD_CS   = 41;
    constexpr int LCD_RST  = 21;
    constexpr int LCD_BL   = 38;

    // Barramento I2C interno (BMI270 0x68, M5PM1 0x6E, ES8311 0x18)
    constexpr int I2C_SCL  = 48;
    constexpr int I2C_SDA  = 47;

    // Audio I2S (ES8311)
    constexpr int I2S_MCLK = 18;
    constexpr int I2S_DOUT = 14;
    constexpr int I2S_BCLK = 17;
    constexpr int I2S_LRCK = 15;
    constexpr int I2S_DIN  = 16;

    // Botoes e Infravermelho
    constexpr int KEY1     = 11;
    constexpr int KEY2     = 12;
    constexpr int IR_TX    = 46;
    constexpr int IR_RX    = 42;

    // Porta Grove HY2.0-4P (Port A)
    constexpr int GROVE_YELLOW = 9;
    constexpr int GROVE_WHITE  = 10;
}