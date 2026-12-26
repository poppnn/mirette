// JC3248W535 : ESP32-S3, AXS15231B 480x320 en QSPI, tactile capacitif.
#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include "app.h"
#include "board.h"

const int BOARD_BACKLIGHT = 1, BOARD_MIC_SCK = 15, BOARD_MIC_WS = 16, BOARD_MIC_SD = 7;  // connecteur P2
static const int PIN_TOUCH_SDA = 4, PIN_TOUCH_SCL = 8;
static const uint8_t TOUCH_ADDR = 0x3B;

// Ce panneau en QSPI ne sait recevoir que des images entières, d'où le canvas en PSRAM.
static Arduino_DataBus *bus = new Arduino_ESP32QSPI(45, 47, 21, 48, 40, 39);
static Arduino_GFX *panel = new Arduino_AXS15231B(bus, GFX_NOT_DEFINED, 0, false, 320, 480);
static Arduino_Canvas *canvas = new Arduino_Canvas(320, 480, panel, 0, 0, 0);

const char *board_begin() {
    if (!psramFound()) return "PSRAM introuvable";
    if (!canvas->begin(40000000)) return "Ecran introuvable";
    canvas->setRotation(1);
    canvas->fillScreen(0);
    canvas->flush();
    Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL, 400000);
    return nullptr;
}

void board_draw(int x, int y, int w, int h, uint16_t *pixels, bool last) {
    canvas->draw16bitRGBBitmap(x, y, pixels, w, h);
    if (last) canvas->flush();
}

bool board_touch(int *x, int *y) {
    static const uint8_t request[11] = {0xB5, 0xAB, 0xA5, 0x5A, 0, 0, 0, 8, 0, 0, 0};
    uint8_t d[8];
    Wire.beginTransmission(TOUCH_ADDR);
    Wire.write(request, sizeof(request));
    if (Wire.endTransmission() != 0 || Wire.requestFrom(TOUCH_ADDR, (uint8_t)sizeof(d)) != sizeof(d)) return false;
    Wire.readBytes(d, sizeof(d));

    int raw_x = (d[2] & 0x0F) << 8 | d[3], raw_y = (d[4] & 0x0F) << 8 | d[5];
    if (d[1] < 1 || d[1] > 2 || raw_x > UI_HEIGHT || raw_y > UI_WIDTH) return false;
    *x = min(raw_y, UI_WIDTH - 1);
    *y = constrain(UI_HEIGHT - raw_x, 0, UI_HEIGHT - 1);
    return true;
}

void board_loop() {}
