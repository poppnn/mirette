// Les cinq pages du tableau de bord, en boucle par glissement vertical.
#include <lvgl.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app.h"

#ifndef FW_VERSION  // fourni par la compilation GitHub
#define FW_VERSION "dev"
#endif

LV_FONT_DECLARE(font_18)
LV_FONT_DECLARE(font_32)
LV_FONT_DECLARE(font_110)

// Éclairage ambre d'instrument de bord : lisible la nuit sans éblouir.
static const lv_color_t BG = LV_COLOR_MAKE(0x0B, 0x0A, 0x08);
static const lv_color_t SURFACE = LV_COLOR_MAKE(0x26, 0x22, 0x1C);
static const lv_color_t TEXT = LV_COLOR_MAKE(0xF4, 0xEC, 0xDD);
static const lv_color_t MUTED = LV_COLOR_MAKE(0xA8, 0x9D, 0x8B);
static const lv_color_t AMBER = LV_COLOR_MAKE(0xFF, 0x9A, 0x1F);
static const lv_color_t RED = LV_COLOR_MAKE(0xFF, 0x4B, 0x33);

enum Page { MUSIC, SPECTRUM, DECIBELS, COMPANION, SETTINGS, PAGE_COUNT };
static lv_obj_t *pages[PAGE_COUNT];
static lv_obj_t *dots[PAGE_COUNT];
static int page = MUSIC;
static MediaState media;

int ui_page() { return page; }

// ---------- Briques communes ----------

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t color, int radius) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, color, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent, int x, int y, const lv_font_t *font, lv_color_t color, const char *text) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, text);
    return l;
}

static lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, int h, bool primary, const lv_font_t *font, const char *text) {
    lv_obj_t *b = box(parent, x, y, w, h, primary ? AMBER : SURFACE, 16);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(b, LV_OPA_60, LV_STATE_PRESSED);
    lv_obj_t *l = label(b, 0, 0, font, primary ? BG : TEXT, text);
    lv_obj_center(l);
    return b;
}

static lv_obj_t *slider(lv_obj_t *parent, int x, int y, int w, int min, int max) {
    lv_obj_t *s = lv_slider_create(parent);
    lv_obj_set_pos(s, x, y);
    lv_obj_set_size(s, w, 14);
    lv_obj_set_ext_click_area(s, 20);
    lv_slider_set_range(s, min, max);
    lv_obj_set_style_bg_color(s, SURFACE, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, AMBER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, TEXT, LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, 9, LV_PART_KNOB);
    return s;
}

// lv_label_set_text redessine et relance le défilement même à texte égal.
static void set_text(lv_obj_t *l, const char *text) {
    if (strcmp(lv_label_get_text(l), text) != 0) lv_label_set_text(l, text);
}

// ---------- Musique ----------

static lv_obj_t *title_label, *artist_label, *play_icon, *volume_slider, *volume_label;

static void show_volume(int percent) {
    char text[8] = "--";
    if (percent >= 0) snprintf(text, sizeof(text), "%d %%", percent);
    set_text(volume_label, text);
}

static void on_media_button(lv_event_t *e) { media_command((MediaCommand)(uintptr_t)lv_event_get_user_data(e)); }

static void on_volume(lv_event_t *e) {
    int value = lv_slider_get_value(volume_slider);
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) show_volume(value);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) media_set_volume(value / 100.0f);
}

static void build_music(lv_obj_t *p) {
    title_label = label(p, 24, 24, &font_32, TEXT, "");
    lv_obj_set_width(title_label, 416);
    lv_label_set_long_mode(title_label, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    artist_label = label(p, 24, 72, &font_18, MUTED, "");
    lv_obj_set_width(artist_label, 416);
    lv_label_set_long_mode(artist_label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(artist_label, 24);

    const struct { int x, w; const char *icon; MediaCommand cmd; } buttons[] = {
        {24, 124, LV_SYMBOL_PREV, CMD_PREVIOUS}, {160, 144, LV_SYMBOL_PLAY, CMD_TOGGLE}, {316, 124, LV_SYMBOL_NEXT, CMD_NEXT}};
    for (auto &b : buttons) {
        lv_obj_t *o = button(p, b.x, 120, b.w, 96, b.cmd == CMD_TOGGLE, &lv_font_montserrat_32, b.icon);
        lv_obj_add_event_cb(o, on_media_button, LV_EVENT_CLICKED, (void *)(uintptr_t)b.cmd);
        if (b.cmd == CMD_TOGGLE) play_icon = lv_obj_get_child(o, 0);
    }

    label(p, 24, 262, &font_18, MUTED, "Volume");
    volume_slider = slider(p, 134, 266, 226, 0, 100);
    lv_obj_add_event_cb(volume_slider, on_volume, LV_EVENT_ALL, nullptr);
    volume_label = label(p, 380, 262, &font_18, TEXT, "--");
    lv_obj_set_width(volume_label, 60);
    lv_obj_set_style_text_align(volume_label, LV_TEXT_ALIGN_RIGHT, 0);
}

static void update_music() {
    if (!media.connected) {
        set_text(title_label, "En attente de l'iPhone");
        set_text(artist_label, "Réglages > Bluetooth > Tableau de bord");
    } else {
        set_text(title_label, media.title[0] ? media.title : "Aucune musique");
        set_text(artist_label, media.artist);
    }
    set_text(play_icon, media.playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    bool usable = media.connected && media.volume >= 0;
    lv_obj_set_state(volume_slider, LV_STATE_DISABLED, !usable);
    if (!lv_slider_is_dragged(volume_slider)) {
        int percent = usable ? (int)lroundf(media.volume * 100) : 0;
        lv_slider_set_value(volume_slider, percent, LV_ANIM_OFF);
        show_volume(usable ? percent : -1);
    }
}

// ---------- Spectre ----------

static const int BANDS = 16, BAR_MAX = 236, BAR_BASE = 272;
static lv_obj_t *bars[BANDS], *peaks[BANDS];
static float levels[BANDS], peak_levels[BANDS];

static void build_spectrum(lv_obj_t *p) {
    for (int i = 0; i < BANDS; i++) {
        bars[i] = box(p, 24 + i * 26, BAR_BASE - 4, 20, 4, AMBER, 3);
        peaks[i] = box(p, 24 + i * 26, BAR_BASE - 10, 20, 3, TEXT, 1);
    }
    label(p, 24, 286, &font_18, MUTED, "Animation simulée, sans micro");
}

// shortcut: spectre inventé, à remplacer par une FFT quand le micro sera branché.
static float simulated_level(int band, uint32_t now) {
    if (!media.playing) return 0;
    float t = now / 1000.0f, low = 1 - band / (float)BANDS;
    float beat = expf(-6 * fmodf(t, 0.5f)) * low * low;
    float wave = 0.5f + 0.5f * sinf(t * (2.1f + band * 0.37f) + band * 1.7f);
    return LV_MIN(1.0f, 0.12f + 0.55f * beat + 0.4f * wave * (0.45f + 0.55f * low));
}

static void update_spectrum(uint32_t now) {
    for (int i = 0; i < BANDS; i++) {
        float target = simulated_level(i, now);
        levels[i] += (target - levels[i]) * (target > levels[i] ? 0.6f : 0.2f);
        peak_levels[i] = LV_MAX(levels[i], peak_levels[i] - 0.012f);
        int h = 4 + (int)(levels[i] * (BAR_MAX - 4));
        lv_obj_set_height(bars[i], h);
        lv_obj_set_y(bars[i], BAR_BASE - h);
        lv_obj_set_y(peaks[i], BAR_BASE - 10 - (int)(peak_levels[i] * (BAR_MAX - 4)));
    }
}

// ---------- Décibels ----------

static const int DB_MIN = 30, DB_MAX = 120, DB_LOUD = 85;
static lv_obj_t *db_value, *db_bar, *db_note;
static float db_peak = 0;

static void build_decibels(lv_obj_t *p) {
    label(p, 24, 24, &font_18, MUTED, "Niveau sonore");
    db_value = label(p, 24, 64, &font_110, TEXT, "--");
    db_bar = lv_bar_create(p);
    lv_obj_set_pos(db_bar, 24, 214);
    lv_obj_set_size(db_bar, 416, 20);
    lv_bar_set_range(db_bar, DB_MIN, DB_MAX);
    lv_obj_set_style_radius(db_bar, 4, LV_PART_MAIN);
    lv_obj_set_style_radius(db_bar, 4, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(db_bar, SURFACE, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(db_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(db_bar, AMBER, LV_PART_INDICATOR);
    for (int db = DB_MIN; db <= DB_MAX; db += 30) {
        char text[8];
        snprintf(text, sizeof(text), "%d", db);
        lv_obj_t *l = label(p, 0, 242, &font_18, MUTED, text);
        lv_obj_update_layout(l);
        int x = 24 + (db - DB_MIN) * 416 / (DB_MAX - DB_MIN) - lv_obj_get_width(l) / 2;
        lv_obj_set_x(l, LV_CLAMP(24, x, 440 - lv_obj_get_width(l)));
    }
    db_note = label(p, 24, 282, &font_18, MUTED, "Micro non branché");
}

static void update_decibels() {
    float db = mic_db();
    if (isnan(db)) return;
    db_peak = LV_MAX(db_peak, db);
    char text[32];
    snprintf(text, sizeof(text), "%d", (int)lroundf(db));
    set_text(db_value, text);
    snprintf(text, sizeof(text), "dB, maximum %d", (int)lroundf(db_peak));
    set_text(db_note, text);
    lv_bar_set_value(db_bar, (int)db, LV_ANIM_OFF);
    lv_color_t color = db >= DB_LOUD ? RED : AMBER;
    lv_obj_set_style_bg_color(db_bar, color, LV_PART_INDICATOR);
}

// ---------- Compagnon ----------

static const int EYE_W = 96, EYE_H = 124, EYE_Y = 152;
static lv_obj_t *eyes[2], *cheeks[2];
static uint32_t happy_until = 0, next_blink = 2000, next_look = 1500;
static float look_x, look_y, goal_x, goal_y, openness = 1, smile;

static void on_pet(lv_event_t *) { happy_until = lv_tick_get() + 2500; }

static void build_companion(lv_obj_t *p) {
    for (auto &eye : eyes) eye = box(p, 0, 0, EYE_W, EYE_H, AMBER, 38);
    // Des ronds couleur du fond remontent sur les yeux pour les plisser en sourire.
    for (auto &cheek : cheeks) cheek = box(p, 0, 0, 150, 150, BG, LV_RADIUS_CIRCLE);
    lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(p, on_pet, LV_EVENT_CLICKED, nullptr);
}

static void update_companion(uint32_t now) {
    if (now > next_look) {
        goal_x = (float)lv_rand(0, 120) - 60;
        goal_y = (float)lv_rand(0, 50) - 25;
        next_look = now + lv_rand(900, 3500);
    }
    bool happy = now < happy_until;
    if (happy) goal_x = goal_y = 0;
    look_x += (goal_x - look_x) * 0.25f;
    look_y += (goal_y - look_y) * 0.25f;
    smile += ((happy ? 1.0f : 0.0f) - smile) * 0.3f;

    bool blinking = now > next_blink && !happy;
    if (now > next_blink + 130) next_blink = now + lv_rand(1800, 5000);
    openness += ((blinking ? 0.06f : 1.0f) - openness) * 0.55f;

    float sway = media.playing ? sinf(now / 1000.0f * 2 * (float)M_PI) : 0;
    int h = LV_MAX(8, (int)(EYE_H * openness));
    for (int i = 0; i < 2; i++) {
        int cx = 164 + i * 136 + (int)(look_x + sway * 10);
        int cy = EYE_Y + (int)(look_y + sway * (i ? 8 : -8));
        lv_obj_set_size(eyes[i], EYE_W, h);
        lv_obj_set_pos(eyes[i], cx - EYE_W / 2, cy - h / 2);
        lv_obj_set_pos(cheeks[i], cx - 75, cy + EYE_H / 2 + 4 - (int)(smile * 88));
    }
}

// ---------- Paramètres ----------

enum { INFO_BLUETOOTH, INFO_BATTERY, INFO_TEMP, INFO_RAM, INFO_PSRAM, INFO_UPTIME, INFO_VERSION, INFO_COUNT };
static lv_obj_t *info[INFO_COUNT], *brightness_slider, *brightness_label;

static void show_brightness(int percent) {
    lv_label_set_text_fmt(brightness_label, "%d %%", percent);
    brightness_show(percent);
}

static void on_brightness(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    int value = lv_slider_get_value(brightness_slider);
    if (code == LV_EVENT_VALUE_CHANGED) show_brightness(value);
    if (code == LV_EVENT_RELEASED) brightness_save(value);
    if (code == LV_EVENT_PRESS_LOST) {  // c'était un changement de page
        lv_slider_set_value(brightness_slider, brightness_get(), LV_ANIM_OFF);
        show_brightness(brightness_get());
    }
}

static void on_forget(lv_event_t *) { media_forget(); }

static void build_settings(lv_obj_t *p) {
    label(p, 24, 24, &font_18, MUTED, "Luminosité");
    brightness_label = label(p, 130, 24, &font_18, TEXT, "");
    lv_obj_set_width(brightness_label, 66);
    lv_obj_set_style_text_align(brightness_label, LV_TEXT_ALIGN_RIGHT, 0);
    brightness_slider = slider(p, 32, 72, 156, 5, 100);
    lv_slider_set_value(brightness_slider, brightness_get(), LV_ANIM_OFF);
    show_brightness(brightness_get());
    lv_obj_add_event_cb(brightness_slider, on_brightness, LV_EVENT_ALL, nullptr);

    lv_obj_t *forget = button(p, 24, 128, 172, 76, false, &font_18, "Oublier l'iPhone");
    lv_obj_add_event_cb(forget, on_forget, LV_EVENT_LONG_PRESSED, nullptr);
    label(p, 24, 214, &font_18, MUTED, "Appui long");

    const char *names[INFO_COUNT] = {"iPhone", "Batterie", "Puce", "RAM libre", "PSRAM libre", "Allumé", "Version"};
    for (int i = 0; i < INFO_COUNT; i++) {
        label(p, 228, 24 + i * 38, &font_18, MUTED, names[i]);
        info[i] = label(p, 340, 24 + i * 38, &font_18, TEXT, "");
        lv_obj_set_width(info[i], 100);
        lv_obj_set_style_text_align(info[i], LV_TEXT_ALIGN_RIGHT, 0);
    }
    set_text(info[INFO_VERSION], FW_VERSION);
}

static void update_settings() {
    SystemInfo s = system_info();
    char text[24];
    set_text(info[INFO_BLUETOOTH], media.connected ? "Connecté" : "Absent");
    snprintf(text, sizeof(text), "%.1f V", s.battery_volts);
    set_text(info[INFO_BATTERY], text);
    snprintf(text, sizeof(text), "%.0f °C", s.chip_temp);
    set_text(info[INFO_TEMP], text);
    snprintf(text, sizeof(text), "%u Ko", (unsigned)(s.free_ram / 1024));
    set_text(info[INFO_RAM], text);
    snprintf(text, sizeof(text), "%.1f Mo", s.free_psram / 1048576.0f);
    set_text(info[INFO_PSRAM], text);
    snprintf(text, sizeof(text), "%u h %02u", (unsigned)(s.uptime_s / 3600), (unsigned)(s.uptime_s / 60 % 60));
    set_text(info[INFO_UPTIME], text);
}

// ---------- Navigation ----------

static void show_dots() {
    for (int i = 0; i < PAGE_COUNT; i++) lv_obj_set_style_bg_color(dots[i], i == page ? AMBER : SURFACE, 0);
}

static void on_gesture(lv_event_t *) {
    lv_indev_t *indev = lv_indev_active();
    lv_dir_t dir = lv_indev_get_gesture_dir(indev);
    if (dir != LV_DIR_TOP && dir != LV_DIR_BOTTOM) return;
    bool up = dir == LV_DIR_TOP;
    page = (page + (up ? 1 : PAGE_COUNT - 1)) % PAGE_COUNT;
    lv_indev_wait_release(indev);  // le bouton sous le doigt ne doit pas se déclencher
    lv_screen_load_anim(pages[page], up ? LV_SCR_LOAD_ANIM_MOVE_TOP : LV_SCR_LOAD_ANIM_MOVE_BOTTOM, 220, 0, false);
    show_dots();
}

static void tick_fast(lv_timer_t *) {
    uint32_t now = lv_tick_get();
    if (page == SPECTRUM) update_spectrum(now);
    if (page == COMPANION) update_companion(now);
}

static void tick_slow(lv_timer_t *) {
    media = media_get();
    update_music();
    update_decibels();
    if (page == SETTINGS) update_settings();
}

void ui_begin() {
    void (*const builders[PAGE_COUNT])(lv_obj_t *) = {build_music, build_spectrum, build_decibels, build_companion, build_settings};
    for (int i = 0; i < PAGE_COUNT; i++) {
        pages[i] = lv_obj_create(nullptr);
        lv_obj_set_style_bg_color(pages[i], BG, 0);
        lv_obj_remove_flag(pages[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(pages[i], on_gesture, LV_EVENT_GESTURE, nullptr);
        builders[i](pages[i]);
        dots[i] = box(lv_layer_top(), 460, 112 + i * 20, 8, 8, SURFACE, LV_RADIUS_CIRCLE);
    }
    show_dots();
    update_companion(0);
    lv_screen_load(pages[page]);
    lv_timer_create(tick_fast, 33, nullptr);
    lv_timer_ready(lv_timer_create(tick_slow, 150, nullptr));
}
