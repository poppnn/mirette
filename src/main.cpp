// Tableau de bord sur JC3248W535 : écran, tactile et réglages.
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <Preferences.h>
#include <Wire.h>
#include <lvgl.h>
#include "app.h"

static const int PIN_BACKLIGHT = 1, PIN_TOUCH_SDA = 4, PIN_TOUCH_SCL = 8, PIN_BATTERY = 5;
static const int BACKLIGHT_CHANNEL = 0;
static const uint8_t TOUCH_ADDR = 0x3B;
static const int WIDTH = 480, HEIGHT = 320;

// Ce panneau en QSPI ne sait recevoir que des images entières, d'où le canvas en PSRAM.
static Arduino_DataBus *bus = new Arduino_ESP32QSPI(45, 47, 21, 48, 40, 39);
static Arduino_GFX *panel = new Arduino_AXS15231B(bus, GFX_NOT_DEFINED, 0, false, 320, 480);
static Arduino_Canvas *canvas = new Arduino_Canvas(320, 480, panel, 0, 0, 0);

static Preferences prefs;

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels) {
    canvas->draw16bitRGBBitmap(area->x1, area->y1, (uint16_t *)pixels, lv_area_get_width(area), lv_area_get_height(area));
    if (lv_display_flush_is_last(display)) canvas->flush();
    lv_display_flush_ready(display);
}

static void read_touch(lv_indev_t *, lv_indev_data_t *out) {
    static const uint8_t request[11] = {0xB5, 0xAB, 0xA5, 0x5A, 0, 0, 0, 8, 0, 0, 0};
    uint8_t d[8];
    out->state = LV_INDEV_STATE_RELEASED;

    Wire.beginTransmission(TOUCH_ADDR);
    Wire.write(request, sizeof(request));
    if (Wire.endTransmission() != 0 || Wire.requestFrom(TOUCH_ADDR, (uint8_t)sizeof(d)) != sizeof(d)) return;
    Wire.readBytes(d, sizeof(d));

    int raw_x = (d[2] & 0x0F) << 8 | d[3], raw_y = (d[4] & 0x0F) << 8 | d[5];
    if (d[1] < 1 || d[1] > 2 || raw_x > HEIGHT || raw_y > WIDTH) return;
    out->point.x = min(raw_y, WIDTH - 1);
    out->point.y = constrain(HEIGHT - raw_x, 0, HEIGHT - 1);
    out->state = LV_INDEV_STATE_PRESSED;
}

int brightness_get() { return constrain(prefs.getInt("lum", 80), 5, 100); }
void brightness_show(int percent) { ledcWrite(BACKLIGHT_CHANNEL, percent * 255 / 100); }
void brightness_save(int percent) {
    prefs.putInt("lum", percent);
    brightness_show(percent);
}

SystemInfo system_info() {
    // Pont diviseur 33k / 100k de la carte
    return {ESP.getFreeHeap(), ESP.getFreePsram(), temperatureRead(), analogReadMilliVolts(PIN_BATTERY) * 1.33f / 1000, millis() / 1000};
}

float mic_db() { return NAN; }

static void halt(const char *message) {
    for (;; delay(1000)) Serial.println(message);
}

SET_LOOP_TASK_STACK_SIZE(16 * 1024);  // LVGL dessine dans loop(), 8 Ko est trop juste

void setup() {
    Serial.begin(115200);
    prefs.begin("tableau");
    if (!psramFound()) halt("PSRAM introuvable");
    if (!canvas->begin(40000000)) halt("Ecran introuvable");
    canvas->setRotation(1);
    canvas->fillScreen(0);
    canvas->flush();
    ledcSetup(BACKLIGHT_CHANNEL, 5000, 8);
    ledcAttachPin(PIN_BACKLIGHT, BACKLIGHT_CHANNEL);
    brightness_show(brightness_get());

    Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL, 400000);

    lv_init();
    lv_tick_set_cb([]() -> uint32_t { return millis(); });
    const size_t buffer_size = WIDTH * 40 * 2;
    void *buffer = heap_caps_malloc(buffer_size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buffer) halt("Memoire insuffisante");
    lv_display_t *display = lv_display_create(WIDTH, HEIGHT);
    lv_display_set_flush_cb(display, flush);
    lv_display_set_buffers(display, buffer, nullptr, buffer_size, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_indev_t *touch = lv_indev_create();
    lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(touch, read_touch);

    media_begin();
    ui_begin();
}

void loop() {
    lv_timer_handler();
    delay(2);
}
