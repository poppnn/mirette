// Tableau de bord : relie l'interface à la carte et garde les réglages.
#include <Arduino.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <lvgl.h>
#include "app.h"
#include "board.h"
#include "net.h"

static const int BACKLIGHT_CHANNEL = 0;
static Preferences prefs;

void brightness_show(int percent) { ledcWrite(BACKLIGHT_CHANNEL, percent * 255 / 100); }
int pref_get(const char *key, int fallback) { return prefs.getInt(key, fallback); }
void pref_set(const char *key, int value) { prefs.putInt(key, value); }

SystemInfo system_info() {
    return {ESP.getFreeHeap(), ESP.getFreePsram(), temperatureRead(), millis() / 1000, getCpuFrequencyMhz()};
}

// Une version reçue sans fil doit être confirmée sur l'écran. Si elle plante ou n'affiche rien, personne ne peut le
// faire, et la puce reprend la précédente au démarrage suivant.
extern "C" bool verifyRollbackLater() { return true; }

bool version_pending() {
    esp_ota_img_states_t state;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;
}

void version_keep() { esp_ota_mark_app_valid_cancel_rollback(); }

static void halt(const char *message) {
    for (;; delay(1000)) Serial.println(message);
}

// LVGL ne choisit pas le cœur de ses deux tâches de dessin, et le premier calcul à virgule les fixerait au hasard,
// peut-être sur le même. platformio.ini fait passer chaque création de tâche par ici : une par cœur.
extern "C" BaseType_t __real_xTaskCreatePinnedToCore(TaskFunction_t, const char *, uint32_t, void *, UBaseType_t, TaskHandle_t *, BaseType_t);
extern "C" BaseType_t __wrap_xTaskCreatePinnedToCore(TaskFunction_t run, const char *name, uint32_t stack, void *arg, UBaseType_t priority, TaskHandle_t *task, BaseType_t core) {
    static int drawers = 0;
    if (strcmp(name, "swdraw") == 0) core = drawers++ & 1;
    return __real_xTaskCreatePinnedToCore(run, name, stack, arg, priority, task, core);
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
    // Deux images entières : l'une part à l'écran pendant que LVGL dessine dans l'autre.
    const size_t buffer_size = UI_WIDTH * UI_HEIGHT * 2;
    void *buffers[2];
    for (void *&b : buffers)
        if (!(b = heap_caps_aligned_calloc(32, 1, buffer_size, MALLOC_CAP_SPIRAM))) halt("Memoire insuffisante");
    lv_display_t *display = lv_display_create(UI_WIDTH, UI_HEIGHT);
    lv_display_set_buffers(display, buffers[0], buffers[1], buffer_size, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, [](lv_display_t *d, const lv_area_t *, uint8_t *pixels) {
        if (lv_display_flush_is_last(d)) board_show((const uint16_t *)pixels);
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

    settings_load();
    NetMode session = (NetMode)pref_get("session", NET_NONE);
    if (session != NET_NONE) {
        pref_set("session", NET_NONE);  // une seule fois : le prochain démarrage est normal
        ui_session_begin();
        net_begin(session);
        return;
    }
    media_begin();
    ui_begin();
    Serial.printf("Pret, RAM libre %u, plus grand bloc %u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
}

void loop() {
    lv_timer_handler();
    delay(1);
}
