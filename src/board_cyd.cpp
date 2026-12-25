// CYD 2,8" ESP32-2432S028 : ILI9341 320x240 en SPI, tactile résistif XPT2046.
#include <Arduino_GFX_Library.h>
#include <SPI.h>
#include "app.h"
#include "board.h"

const int BOARD_WIDTH = 320, BOARD_HEIGHT = 240, BOARD_BACKLIGHT = 21;
static const int PIN_TOUCH_CS = 33, PIN_BOOT = 0;

static Arduino_DataBus *bus = new Arduino_ESP32SPI(2, 15, 14, 13, 12, HSPI);
static Arduino_GFX *panel = new Arduino_ILI9341(bus, GFX_NOT_DEFINED, 1);
static SPIClass touch_spi(VSPI);

const char *board_begin() {
    if (!panel->begin(55000000)) return "Ecran introuvable";
    panel->invertDisplay(pref_get("inverse", 1));
    panel->fillScreen(0);
    pinMode(PIN_BOOT, INPUT_PULLUP);
    pinMode(PIN_TOUCH_CS, OUTPUT);
    digitalWrite(PIN_TOUCH_CS, HIGH);
    touch_spi.begin(25, 39, 32, -1);
    return nullptr;
}

void board_draw(int x, int y, int w, int h, uint16_t *pixels, bool) { panel->draw16bitRGBBitmap(x, y, pixels, w, h); }

static int median(int a, int b, int c) { return max(min(a, b), min(max(a, b), c)); }

bool board_touch(int *x, int *y) {
    // shortcut: étalonnage moyen du CYD, à régler ici si le toucher tombe à côté sur une autre dalle
    static const int X_LEFT = 200, X_RIGHT = 3700, Y_TOP = 240, Y_BOTTOM = 3800, PRESSURE = 400;
    int rx[3], ry[3];
    touch_spi.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
    digitalWrite(PIN_TOUCH_CS, LOW);
    touch_spi.transfer(0xB1);
    int pressure = (touch_spi.transfer16(0xC1) >> 3) + 4095;
    pressure -= touch_spi.transfer16(0x91) >> 3;
    touch_spi.transfer16(0x91);  // la première mesure est toujours bruitée
    for (int i = 0; i < 3; i++) {
        rx[i] = touch_spi.transfer16(0xD1) >> 3;
        ry[i] = touch_spi.transfer16(i < 2 ? 0x91 : 0xD0) >> 3;
    }
    touch_spi.transfer16(0);
    digitalWrite(PIN_TOUCH_CS, HIGH);
    touch_spi.endTransaction();
    if (pressure < PRESSURE) return false;
    *x = constrain(map(median(rx[0], rx[1], rx[2]), X_LEFT, X_RIGHT, 0, BOARD_WIDTH), 0, BOARD_WIDTH - 1);
    *y = constrain(map(median(ry[0], ry[1], ry[2]), Y_TOP, Y_BOTTOM, 0, BOARD_HEIGHT), 0, BOARD_HEIGHT - 1);
    return true;
}

float board_battery() { return 0; }

// Selon la dalle montée sur le CYD, les couleurs peuvent sortir en négatif : le bouton BOOT les rétablit.
void board_loop() {
    static bool was_down = false;
    bool down = digitalRead(PIN_BOOT) == LOW;
    if (down && !was_down) {
        int inverted = !pref_get("inverse", 1);
        pref_set("inverse", inverted);
        panel->invertDisplay(inverted);
        delay(50);  // rebonds du bouton
    }
    was_down = down;
}
