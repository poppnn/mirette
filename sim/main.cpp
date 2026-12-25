// Fait tourner l'interface sur PC avec un faux doigt et un faux iPhone, vérifie le comportement et écrit des captures.
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <lvgl.h>
#include "../src/ams_protocol.h"

static MediaState media = {false, false, -1, "", ""};
static int last_command = -1, brightness = 80, forgotten = 0;
static float db = NAN;

void media_begin() {}
MediaState media_get() { return media; }
void media_command(MediaCommand c) { last_command = c; }
void media_set_volume(float v) { media.volume = v; }
void media_forget() { forgotten++; }
SystemInfo system_info() { return {182 * 1024, 7600 * 1024, 47, 4.1f, 5025}; }
int brightness_get() { return brightness; }
void brightness_show(int) {}
void brightness_save(int p) { brightness = p; }
float mic_db() { return db; }

static uint32_t now_ms = 0;
static uint16_t frame[320][480];
static lv_indev_data_t finger;

static void run(int ms) {
    for (int i = 0; i < ms; i += 5) {
        now_ms += 5;
        lv_timer_handler();
    }
}

static void drag(int x0, int y0, int x1, int y1) {
    finger.state = LV_INDEV_STATE_PRESSED;
    for (int i = 0; i <= 8; i++) {
        finger.point = {x0 + (x1 - x0) * i / 8, y0 + (y1 - y0) * i / 8};
        run(35);
    }
    finger.state = LV_INDEV_STATE_RELEASED;
    run(400);
}

static void capture(const char *name) {
    char path[64];
    snprintf(path, sizeof(path), "sim/out/%s.ppm", name);
    FILE *f = fopen(path, "wb");
    assert(f && "lancer depuis la racine du projet, avec le dossier sim/out");
    fprintf(f, "P6 480 320 255\n");
    for (auto &row : frame)
        for (uint16_t p : row) {
            uint8_t rgb[] = {(uint8_t)((p >> 11) * 255 / 31), (uint8_t)((p >> 5 & 63) * 255 / 63), (uint8_t)((p & 31) * 255 / 31)};
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

static void notify(uint8_t entity, uint8_t attribute, const char *text) {
    uint8_t d[256] = {entity, attribute, 0};
    size_t n = strlen(text);
    memcpy(d + 3, text, n);
    ams_apply(media, d, n + 3);
}

static void test_protocol() {
    notify(AMS_PLAYER, PLAYER_PLAYBACK, "1,1.0,12.3");
    assert(media.playing);
    notify(AMS_PLAYER, PLAYER_PLAYBACK, "0,0.0,12.3");
    assert(!media.playing);
    notify(AMS_PLAYER, PLAYER_VOLUME, "0.5");
    notify(AMS_PLAYER, PLAYER_VOLUME, "9");
    assert(media.volume == 0.5f);
    char big[201];
    memset(big, 'a', 200);
    big[200] = 0;
    notify(AMS_TRACK, TRACK_TITLE, big);
    assert(strlen(media.title) == 127);
    uint8_t runt[2] = {2, 2};
    ams_apply(media, runt, 2);
    assert(strlen(media.title) == 127);

    for (int start = 0; start <= 16; start++)
        for (int goal = 0; goal <= 100; goal++) {
            float v = start / 16.0f, target = goal / 100.0f;
            int steps = 0, dir;
            while ((dir = volume_step(v, target))) {
                v += dir / 16.0f;
                assert(++steps <= 16);
            }
            assert(fabsf(v - target) <= 0.0321f);
        }
}

int main() {
    test_protocol();
    media = {false, false, -1, "", ""};

    lv_init();
    lv_tick_set_cb([]() -> uint32_t { return now_ms; });
    static uint8_t buffer[480 * 40 * 2];
    lv_display_t *display = lv_display_create(480, 320);
    lv_display_set_buffers(display, buffer, nullptr, sizeof(buffer), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, [](lv_display_t *d, const lv_area_t *a, uint8_t *px) {
        int w = lv_area_get_width(a);
        for (int y = a->y1; y <= a->y2; y++, px += w * 2) memcpy(&frame[y][a->x1], px, w * 2);
        lv_display_flush_ready(d);
    });
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, [](lv_indev_t *, lv_indev_data_t *out) {
        out->point = finger.point;
        out->state = finger.state;
    });

    ui_begin();
    run(300);
    capture("1_attente");

    media.connected = true;
    notify(AMS_TRACK, TRACK_TITLE, "Déjà vu à l'été");
    notify(AMS_TRACK, TRACK_ARTIST, "Zoë & François Œuvre");
    notify(AMS_PLAYER, PLAYER_PLAYBACK, "1,1.0,3");
    notify(AMS_PLAYER, PLAYER_VOLUME, "0.625");
    run(300);
    capture("1_musique");

    drag(230, 160, 230, 160);
    assert(last_command == CMD_TOGGLE);
    drag(380, 160, 380, 160);
    assert(last_command == CMD_NEXT);
    drag(80, 160, 80, 160);
    assert(last_command == CMD_PREVIOUS);
    drag(270, 272, 340, 272);
    assert(media.volume > 0.8f && ui_page() == 0);

    // Glisser depuis un bouton ou un curseur change de page sans rien déclencher.
    last_command = -1;
    float volume = media.volume;
    const char *names[] = {"1", "2_spectre", "3_decibels", "4_compagnon", "5_parametres"};
    for (int i = 1; i <= 5; i++) {
        drag(230, 270, 230, 90);
        assert(ui_page() == i % 5);
        run(1200);
        if (i < 5) capture(names[i]);
        if (i == 2) {
            db = 91;
            run(300);
            capture("3_decibels_fort");
        }
        if (i == 3) {
            drag(200, 150, 200, 150);
            run(400);
            capture("4_compagnon_content");
        }
        if (i == 4) {
            drag(110, 160, 110, 160);
            assert(forgotten == 0);
            finger = {};
            finger.point = {110, 160};
            finger.state = LV_INDEV_STATE_PRESSED;
            run(700);
            finger.state = LV_INDEV_STATE_RELEASED;
            run(100);
            assert(forgotten == 1);
            drag(110, 79, 60, 79);
            assert(brightness < 50 && ui_page() == 4);
        }
    }
    assert(last_command == -1 && media.volume == volume);
    drag(230, 90, 230, 270);
    assert(ui_page() == 4);

    puts("OK");
    return 0;
}
