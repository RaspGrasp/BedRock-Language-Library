# Display drivers

### `oled_ssd1306.br`
Bit-banged I2C driver for the SSD1306 128x64 OLED (SDA=GPIO10, SCL=GPIO7, addr 0x3C).

Depends on: `k_types.br`

### `font5x7.br`
5x7 bitmap font, A-Z + digits.

Depends on: `oled_ssd1306.br`

### `st7789.br`
Bit-banged SPI driver for the ST7789 172x320 colour TFT, targeting the ESP32-C3 on RISC-V: init, fill, pixel, RGB565 colours and text. The pin constants at the top of st7789.br (TFT_SCLK_PIN, TFT_MOSI_PIN, TFT_CS_PIN, TFT_DC_PIN, TFT_RES_PIN) are placeholders; change them for your own wiring.

Depends on: `font5x7.br`, `k_types.br`

Full package (README, test program, emulator source, decoded framebuffer): `/library/packages/st7789/`
