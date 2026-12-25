// Tableau de bord : relie l'interface à la carte et garde les réglages.
#include <Arduino.h>
#include <Preferences.h>
#include <lvgl.h>
#include "app.h"
#include "board.h"

static const int BACKLIGHT_CHANNEL = 0;
static Preferences prefs;

void brightness_show(int percent) { ledcWrite(BACKLIGHT_CHANNEL, percent * 255 / 100); }
int pref_get(const char *key, int fallback) { return prefs.getInt(key, fallback); }
void pref_set(const char *key, int value) { prefs.putInt(key, value); }

SystemInfo system_info() {
#if CONFIG_IDF_TARGET_ESP32
    float temp = NAN;  // le capteur de l'ESP32 classique n'est pas étalonné, il affiche souvent 53 °C en permanence
#else
    float temp = temperatureRead();
#endif
    return {ESP.getFreeHeap(), ESP.getFreePsram(), temp, millis() / 1000};
}

float mic_db() { return NAN; }

static void halt(const char *message) {
    for (;; delay(1000)) Serial.println(message);
}

SET_LOOP_TASK_STACK_SIZE(16 * 1024);  // LVGL dessine dans loop(), 8 Ko est trop juste

void setup() {
    Serial.begin(115200);
    prefs.begin("tableau");
    if (const char *error = board_begin()) halt(error);
    ledcSetup(BACKLIGHT_CHANNEL, 5000, 8);
    ledcAttachPin(BOARD_BACKLIGHT, BACKLIGHT_CHANNEL);

    lv_init();
    lv_tick_set_cb([]() -> uint32_t { return millis(); });
    const size_t buffer_size = UI_WIDTH * 40 * 2;
    void *buffer = heap_caps_malloc(buffer_size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buffer) halt("Memoire insuffisante");
    lv_display_t *display = lv_display_create(UI_WIDTH, UI_HEIGHT);
    lv_display_set_buffers(display, buffer, nullptr, buffer_size, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, [](lv_display_t *d, const lv_area_t *a, uint8_t *pixels) {
        board_draw(a->x1, a->y1, lv_area_get_width(a), lv_area_get_height(a), (uint16_t *)pixels, lv_display_flush_is_last(d));
        lv_display_flush_ready(d);
    });
    lv_indev_t *touch = lv_indev_create();
    lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(touch, [](lv_indev_t *, lv_indev_data_t *out) {
        int x, y;
        out->state = LV_INDEV_STATE_RELEASED;
        if (!board_touch(&x, &y)) return;
        out->point.x = x;
        out->point.y = y;
        out->state = LV_INDEV_STATE_PRESSED;
    });

    media_begin();
    ui_begin();
    Serial.printf("Pret, RAM libre %u, plus grand bloc %u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
}

void loop() {
    lv_timer_handler();
    board_loop();
    delay(2);
}
