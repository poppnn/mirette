// Fait tourner l'interface sur PC avec un faux doigt et un faux iPhone, vérifie le comportement et écrit des captures.
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <lvgl.h>
#include <map>
#include <string>
#include "../src/ams_protocol.h"
#include "../src/audio.h"
#include "../src/eyes.h"

static const MediaState EMPTY = {false, false, 0, 0, 0, 0, -1, "", ""};
static MediaState media = EMPTY;
static int last_command = -1, forgotten = 0;
static std::map<std::string, int> prefs;
static float db = NAN;

void media_begin() {}
MediaState media_get() { return media; }
void media_command(MediaCommand c) { last_command = c; }
void media_set_volume(float v) { media.volume = v; }
void media_forget() { forgotten++; }
SystemInfo system_info() { return {182 * 1024, 7600 * 1024, 47, 5025}; }
static int shown = 0;
void brightness_show(int p) { shown = p; }
int pref_get(const char *k, int d) { return prefs.count(k) ? prefs[k] : d; }
void pref_set(const char *k, int v) { prefs[k] = v; }

static const char *const OUT = UI_WIDTH == 480 ? "sim/out/" : "sim/out_cyd/";
LV_FONT_DECLARE(font_18)
LV_FONT_DECLARE(font_32)
static uint32_t now_ms = 0;
static bool mic_wanted = false, music_heard = false;

// Morceau de synthèse à 120 coups par minute : grosse caisse, basse, accords, charleston.
static void fake_music(int32_t *out, uint32_t ms) {
    for (int i = 0; i < AUDIO_BLOCK; i++) {
        float t = ms / 1000.0f + i / (float)AUDIO_RATE, beat = fmodf(t, 0.5f), half = fmodf(t + 0.25f, 0.5f), turn = 2 * (float)M_PI;
        float v = 0.5f * expf(-9 * beat) * sinf(turn * (60 * beat + 6 * (1 - expf(-20 * beat))));
        v += 0.12f * expf(-3 * fmodf(t, 0.25f)) * sinf(turn * (int(t) % 2 ? 110 : 82) * t);
        v += 0.05f * sinf(turn * (440 + 220 * (int(t * 4) % 3)) * t) * (0.5f + 0.5f * sinf(turn * t));
        v += 0.06f * expf(-30 * half) * (rand() / (float)RAND_MAX - 0.5f);
        out[i] = (int32_t)(v * 0.3f * 8388607) * 256;
    }
}

void mic_enable(bool on) { mic_wanted = on; }
bool mic_read(float *out_db, float *bands) {
    static AudioAnalyzer analyzer;
    static int32_t block[AUDIO_BLOCK];
    if (!mic_wanted || (!music_heard && isnan(db))) return false;
    memset(bands, 0, sizeof(float) * AUDIO_BANDS);
    if (music_heard) {
        fake_music(block, now_ms);
        assert(analyzer.run(block));
        memcpy(bands, analyzer.bands, sizeof(analyzer.bands));
    }
    *out_db = isnan(db) ? analyzer.db : db;
    return true;
}
static uint16_t frame[UI_HEIGHT][UI_WIDTH];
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

static void write_frame(FILE *f) {
    fprintf(f, "P6 %d %d 255\n", UI_WIDTH, UI_HEIGHT);
    for (auto &row : frame)
        for (uint16_t p : row) {
            uint8_t rgb[] = {(uint8_t)((p >> 11) * 255 / 31), (uint8_t)((p >> 5 & 63) * 255 / 63), (uint8_t)((p & 31) * 255 / 31)};
            fwrite(rgb, 1, 3, f);
        }
}

static void capture(const char *name) {
    char path[64];
    snprintf(path, sizeof(path), "%s%s.ppm", OUT, name);
    FILE *f = fopen(path, "wb");
    assert(f && "lancer depuis la racine du projet, avec le dossier sim/out");
    write_frame(f);
    fclose(f);
}

static void notify(uint8_t entity, uint8_t attribute, const char *text) {
    uint8_t d[256] = {entity, attribute, 0};
    size_t n = strlen(text);
    memcpy(d + 3, text, n);
    ams_apply(media, d, n + 3, now_ms);
}

static void test_audio() {
    static AudioAnalyzer a;
    static int32_t block[AUDIO_BLOCK] = {};
    assert(!a.run(block));  // fil débranché
    auto loudest = [&](float hz) {
        for (int i = 0; i < AUDIO_BLOCK; i++) block[i] = (int32_t)(0.0709f * 8388607 * sinf(2 * (float)M_PI * hz * i / AUDIO_RATE)) * 256;
        assert(a.run(block));
        int best = 0;
        for (int b = 1; b < AUDIO_BANDS; b++) if (a.bands[b] > a.bands[best]) best = b;
        return best;
    };
    assert(loudest(100) <= 3 && abs(loudest(1000) - 11) <= 1 && loudest(6000) >= 18);
    assert(fabsf(a.db - 94) < 0.5f);  // -26 dBFS = 94 dB pour l'INMP441
}

static void test_protocol() {
    notify(AMS_PLAYER, PLAYER_PLAYBACK, "1,1.0,12.3");
    assert(media.playing && media.elapsed == 12.3f && media.rate == 1);
    notify(AMS_PLAYER, PLAYER_PLAYBACK, "1");
    assert(media.playing && media.elapsed == 0);
    notify(AMS_TRACK, TRACK_DURATION, "nan");
    assert(media.duration == 0);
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
    ams_apply(media, runt, 2, 0);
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

    // Changer d'avis pendant que le volume monte : la nouvelle cible est suivie.
    VolumeStepper stepper;
    float v = 0.25f;
    for (int i = 0; i < 4; i++) v += stepper.next(v, 1) / 16.0f;
    assert(v == 0.5f);
    for (int i = 0; i < 20; i++) v += stepper.next(v, 0.1f) / 16.0f;
    assert(fabsf(v - 0.1f) <= 0.0321f);
    assert(stepper.next(0.5f, 0.8f) == 1 && stepper.next(0.9f, 0.8f) == 0);  // cible dépassée : on s'arrête
}

// « program film <accent> <yeux> » : images du compagnon, à assembler en vidéo.
static void film(int accent, int eyes) {
    char path[64];
    snprintf(path, sizeof(path), "%sfilm_%d.ppm", OUT, eyes);
    FILE *f = fopen(path, "wb");
    assert(f);
    auto record = [&](int ms, const char *name) {
        for (int t = 0; t < ms; t += 65) {
            run(65);
            write_frame(f);
        }
        snprintf(path, sizeof(path), "%s_%d", name, eyes);
        capture(path);
    };
    auto touch = [&] {
        finger.point = {240, 160};
        finger.state = LV_INDEV_STATE_PRESSED;
        run(65);
        finger.state = LV_INDEV_STATE_RELEASED;
        record(195, "tmp");
    };
    prefs = {{"accent", accent}, {"yeux", eyes}};
    ui_begin();
    for (int i = 0; i < 3; i++) drag(240, 280, 240, 100);
    record(2600, "neutre");
    touch();
    record(1800, "content");
    mic_wanted = music_heard = media.playing = true;
    record(6000, "danse");
    record(125, "danse_b");
    media.playing = music_heard = false;
    db = 60;
    record(1200, "tmp");
    db = 95;
    record(900, "surpris");
    db = NAN;
    mic_wanted = false;
    record(900, "tmp");
    for (int i = 0; i < 4; i++) touch();
    record(1500, "boude");
    run(64000);
    record(3000, "dort");
    fclose(f);
}

int main(int argc, char **argv) {
    test_protocol();
    test_audio();
    media = EMPTY;

    lv_init();
    lv_tick_set_cb([]() -> uint32_t { return now_ms; });
    static uint8_t buffer[UI_WIDTH * 40 * 2];
    lv_display_t *display = lv_display_create(UI_WIDTH, UI_HEIGHT);
    lv_display_set_buffers(display, buffer, nullptr, sizeof(buffer), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, [](lv_display_t *d, const lv_area_t *a, uint8_t *px) {
        int w = lv_area_get_width(a);
        for (int y = a->y1; y <= a->y2; y++, px += w * 2) memcpy(&frame[y][a->x1], px, w * 2);
        lv_display_flush_ready(d);
    });
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, [](lv_indev_t *, lv_indev_data_t *out) {
        // les gestes sont écrits en 480x320
        out->point.x = finger.point.x * UI_WIDTH / 480;
        out->point.y = finger.point.y * UI_WIDTH / 480 + (UI_HEIGHT - UI_WIDTH * 2 / 3) / 2;
        out->state = finger.state;
    });

    if (argc == 4) {
        film(atoi(argv[2]), atoi(argv[3]));
        return 0;
    }
    ui_begin();
    run(300);
    capture("1_attente");

    media.connected = true;
    notify(AMS_TRACK, TRACK_TITLE, "夜に駆ける \U0001F525 Καλημέρα");
    notify(AMS_TRACK, TRACK_ARTIST, "椎名林檎");
    run(300);
    capture("1_langues");
    lv_font_glyph_dsc_t glyph;
    for (uint32_t letter : {0x591Cu, 0x03BCu, 0x00E9u, 0x0434u}) {  // 夜 μ é д
        assert(lv_font_get_glyph_dsc(&font_18, &glyph, letter, 0));
        assert(lv_font_get_glyph_dsc(&font_32, &glyph, letter, 0));
    }
    notify(AMS_TRACK, TRACK_TITLE, "Midnight City");
    notify(AMS_TRACK, TRACK_ARTIST, "M83");
    notify(AMS_TRACK, TRACK_DURATION, "244");
    notify(AMS_PLAYER, PLAYER_PLAYBACK, "1,1.0,71");
    notify(AMS_PLAYER, PLAYER_VOLUME, "0.625");
    run(300);
    capture("1_musique");

    auto tap = [](int x, int y) { drag(x, y, x, y); };
    tap(240, 186);
    assert(last_command == CMD_TOGGLE);
    tap(360, 186);
    assert(last_command == CMD_NEXT);
    tap(120, 186);
    assert(last_command == CMD_PREVIOUS);
    drag(275, 286, 330, 286);
    assert(media.volume > 0.8f && ui_page() == 0);

    // Glisser depuis un bouton ou un curseur change de page sans rien déclencher.
    last_command = -1;
    float volume = media.volume;
    auto next = [] {
        int before = ui_page();
        drag(240, 280, 240, 100);
        assert(ui_page() == (before + 1) % 6);
        run(1200);
    };
    next();
    capture("2_spectre");
    next();
    capture("3_decibels");
    mic_wanted = true;
    db = 72;
    run(600);
    capture("3_decibels_72");
    db = NAN;
    mic_wanted = false;

    next();
    capture("4_compagnon_danse");
    for (int i = 0; i < 5; i++) {  // des caresses espacées ne le font pas bouder, même en musique
        tap(240, 160);
        assert(ui_mood() == MOOD_HAPPY);
        run(5000);
    }
    notify(AMS_PLAYER, PLAYER_PLAYBACK, "0,0,71");
    run(1500);
    capture("4_compagnon");
    tap(240, 160);
    run(300);
    capture("4_compagnon_content");
    for (int i = 0; i < 4; i++) tap(240, 160);
    run(500);
    assert(ui_mood() == MOOD_GRUMPY);
    capture("4_compagnon_boude");
    run(3000);
    mic_wanted = true;
    db = 60;
    run(3000);
    db = 95;
    run(300);
    assert(ui_mood() == MOOD_SURPRISED);
    capture("4_compagnon_surpris");
    run(9000);
    assert(ui_mood() != MOOD_SURPRISED);  // un bruit fort qui dure ne surprend plus
    db = NAN;
    mic_wanted = false;
    run(70000);
    capture("4_compagnon_dort");

    next();
    capture("5_reglages");
    assert(shown == 80);
    drag(320, 195, 250, 195);
    assert(prefs["lum"] < 60 && shown == prefs["lum"] && ui_page() == 4);
    tap(222, 46);
    assert(prefs["accent"] == 1);
    tap(295, 120);
    tap(295, 268);
    assert(prefs["micro"] == 1 && mic_wanted);
    tap(197, 268);
    assert(prefs["micro"] == 0 && !mic_wanted);
   
    assert(prefs["yeux"] == 1);
    capture("5_reglages_ocean");

    next();
    capture("6_systeme");
    tap(240, 268);
    assert(forgotten == 0);
    finger.point = {240, 268};
    finger.state = LV_INDEV_STATE_PRESSED;
    run(700);
    finger.state = LV_INDEV_STATE_RELEASED;
    run(100);
    assert(forgotten == 1);

    next();
    assert(ui_page() == 0 && last_command == -1 && media.volume == volume);
    drag(240, 100, 240, 280);
    assert(ui_page() == 5);

    puts("OK");
    return 0;
}
