// Les pages du tableau de bord, en boucle par glissement vertical. Style « Fluid » du M5Dial Music.
#include <lvgl.h>
#include <src/draw/lv_image_decoder_private.h>
#include <initializer_list>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "audio.h"
#include "eyes.h"
#include "govee.h"
#include "outfits.h"

// Boucles de dessin en mémoire interne : la flash et la PSRAM partagent le même chemin, déjà chargé par les images.
#ifdef ESP_PLATFORM
#include <esp_attr.h>
#define FAST IRAM_ATTR
#else
#define FAST
#endif

LV_FONT_DECLARE(font_caption)
LV_FONT_DECLARE(font_18)
LV_FONT_DECLARE(font_32)
LV_FONT_DECLARE(font_110)
LV_FONT_DECLARE(font_icons)
#define ICON_PREVIOUS "\xEF\x81\x8A"
#define ICON_PLAY "\xEF\x81\x8B"
#define ICON_PAUSE "\xEF\x81\x8C"
#define ICON_NEXT "\xEF\x81\x8E"
#define ICON_LEFT "\xEF\x81\x93"
#define ICON_RIGHT "\xEF\x81\x94"

// Couleurs du M5Dial Music
static const lv_color_t GROUND = LV_COLOR_MAKE(0x0B, 0x0B, 0x0F);
static const lv_color_t SURFACE1 = LV_COLOR_MAKE(0x17, 0x17, 0x1D);
static const lv_color_t SURFACE2 = LV_COLOR_MAKE(0x23, 0x23, 0x2B);
static const lv_color_t HAIRLINE = LV_COLOR_MAKE(0x2E, 0x2E, 0x38);
static const lv_color_t INK = LV_COLOR_MAKE(0xF5, 0xF5, 0xF7);
static const lv_color_t INK2 = LV_COLOR_MAKE(0xB3, 0xB3, 0xBE);
static const lv_color_t INK3 = LV_COLOR_MAKE(0x8A, 0x8A, 0x97);
static const lv_color_t POSITIVE = LV_COLOR_MAKE(0x32, 0xD7, 0x4B);
static const lv_color_t NEGATIVE = LV_COLOR_MAKE(0xFF, 0x45, 0x3A);

// Ember, Ocean, Lime, Gold, Rose, Mono : début et fin du dégradé
static const uint32_t ACCENTS[][2] = {{0xFF7A45, 0xFF2E7E}, {0x3EE0FF, 0x4A6DFF}, {0xD4FF4A, 0x2FE39A},
                                      {0xFFD84A, 0xFF8F3D}, {0xFFB3C2, 0xFF4D6D}, {0xFFFFFF, 0x9D9DAB}};
static const int ACCENT_COUNT = 6;

static const int W = UI_WIDTH, H = UI_HEIGHT;

enum Page { MUSIC, SPECTRUM, DECIBELS, COMPANION, LEDS, OPTIONS, SYSTEM, PAGE_COUNT };
static lv_obj_t *pages[PAGE_COUNT], *dots[PAGE_COUNT];
static int page = MUSIC;
static MediaState media;
static PhoneState phone;
static ClockTime clock_time;
static bool clock_known;

static lv_color_t accent_a, accent_b;
static lv_style_t style_fill, style_accent_text;                 // suivent l'accent choisi

int ui_page() { return page; }

// ---------- Accent ----------

static uint16_t pack(lv_color_t c) { return lv_color_to_u16(c); }
static lv_color_t accent_at(float t) { return lv_color_mix(accent_b, accent_a, (uint8_t)(LV_CLAMP(0.0f, t, 1.0f) * 255)); }

// Les animations avancent selon le temps écoulé, pas le nombre d'images : même vitesse à 20 ou à 60 images/s.
static float step33 = 1;  // durée de la dernière image, en pas de 33 ms
static float ease(float per_step) { return 1 - powf(1 - per_step, step33); }

static inline uint16_t blend(uint16_t under, uint16_t over, float a) {
    int t = (int)(a * 32);
    uint32_t u = (under | (uint32_t)under << 16) & 0x07E0F81F, o = (over | (uint32_t)over << 16) & 0x07E0F81F;
    uint32_t m = (u + ((o - u) * t >> 5)) & 0x07E0F81F;
    return m | m >> 16;
}

// Halo de l'accent venu du haut. Sans garder d'image entière en mémoire : l'intensité (moitié
// gauche, un point sur deux) et la couleur de chaque niveau, tramée 4x4 car le RGB565 ferait des bandes.
static uint8_t halo[H / 2][W / 4];
static uint16_t halo_colors[64][16];

static void build_halo() {
    for (int y = 0; y < H / 2; y++)
        for (int x = 0; x < W / 4; x++) {
            float dx = (2 * x + 1 - W / 2) * 0.5f, dy = (2 * y + 1) + 40;
            float d = sqrtf(dx * dx + dy * dy) * 0.75f;
            float a = d > 115 ? 0.06f * (210 - d) / 95 : 0.06f + 0.26f * (115 - d) / 85;
            halo[y][x] = (uint8_t)(LV_CLAMP(0.0f, a, 0.32f) / 0.32f * 63);
        }
}

static void color_halo() {
    static const uint8_t BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    for (int level = 0; level < 64; level++) {
        float a = level * 0.32f / 63;
        auto channel = [&](int from, int to, float step, int max, float dither) {
            return LV_MIN(max, (int)((from + (to - from) * a) / step + dither));
        };
        for (int i = 0; i < 16; i++) {
            float dither = BAYER[i] / 16.0f;
            halo_colors[level][i] = channel(GROUND.red, accent_b.red, 8, 31, dither) << 11 |
                                    channel(GROUND.green, accent_b.green, 4, 63, dither) << 5 |
                                    channel(GROUND.blue, accent_b.blue, 8, 31, dither);
        }
    }
}

// Image calculée ligne par ligne au moment où LVGL la dessine, sans la garder en mémoire.
struct Painted {
    lv_image_dsc_t dsc;
    int x, y;            // position dans la page, pour le halo dessous
    lv_obj_t *page;      // le halo reste immobile quand elle glisse ; nullptr : tout l'écran
    void (*paint)(const Painted &image, int y, int x1, int x2, uint16_t *out);  // par-dessus le halo
};

static void painted_init(Painted &image, lv_obj_t *page, int x, int y, int w, int h) {
    image.dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    image.dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    image.dsc.header.w = w;
    image.dsc.header.h = h;
    image.dsc.header.stride = w * 2;
    image.dsc.data = (const uint8_t *)&image;  // se désigne elle-même : c'est ainsi qu'on la reconnaît
    image.x = x;
    image.y = y;
    image.page = page;
}

static lv_result_t painter_info(lv_image_decoder_t *, lv_image_decoder_dsc_t *d, lv_image_header_t *header) {
    if (d->src_type != LV_IMAGE_SRC_VARIABLE) return LV_RESULT_INVALID;
    const lv_image_dsc_t *image = (const lv_image_dsc_t *)d->src;
    if (image->data != (const uint8_t *)image) return LV_RESULT_INVALID;
    *header = image->header;
    return LV_RESULT_OK;
}

// Les deux cœurs dessinent en même temps, parfois la même image : chacun a sa ligne.
struct PaintedLine {
    lv_draw_buf_t buffer;
    uint16_t pixels[W];
};

static lv_result_t painter_open(lv_image_decoder_t *, lv_image_decoder_dsc_t *d) {
    d->user_data = lv_malloc(sizeof(PaintedLine));
    return d->user_data ? LV_RESULT_OK : LV_RESULT_INVALID;
}

static void painter_close(lv_image_decoder_t *, lv_image_decoder_dsc_t *d) { lv_free(d->user_data); }

static lv_result_t FAST painter_line(lv_image_decoder_t *, lv_image_decoder_dsc_t *d, const lv_area_t *full, lv_area_t *done) {
    PaintedLine &own = *(PaintedLine *)d->user_data;
    uint16_t *line = own.pixels;
    int y = done->y1 == LV_COORD_MIN ? full->y1 : done->y1 + 1;
    if (y > full->y2) return LV_RESULT_INVALID;
    *done = {full->x1, y, full->x2, y};

    const Painted &image = *(const Painted *)d->src;
    lv_area_t page = {};
    if (image.page) lv_obj_get_coords(image.page, &page);
    int w = lv_area_get_width(full), screen_y = LV_CLAMP(0, page.y1 + image.y + y, H - 1);
    const uint8_t *levels_row = halo[screen_y / 2];
    const uint16_t *colors = halo_colors[0] + (screen_y & 3) * 4;
    int x = image.x + full->x1, end = x + w, middle = LV_CLAMP(x, W / 2, end);
    uint16_t *out = line;
    for (; x < middle; x++) *out++ = colors[levels_row[x >> 1] * 16 + (x & 3)];
    for (; x < end; x++) *out++ = colors[levels_row[(W - 1 - x) >> 1] * 16 + (x & 3)];
    if (image.paint) image.paint(image, y, full->x1, full->x2, line);
    lv_draw_buf_init(&own.buffer, w, 1, LV_COLOR_FORMAT_RGB565, w * 2, line, sizeof(own.pixels));
    d->decoded = &own.buffer;
    return LV_RESULT_OK;
}

static void painter_begin() {
    lv_image_decoder_t *painter = lv_image_decoder_create();
    lv_image_decoder_set_info_cb(painter, painter_info);
    lv_image_decoder_set_open_cb(painter, painter_open);
    lv_image_decoder_set_close_cb(painter, painter_close);
    lv_image_decoder_set_get_area_cb(painter, painter_line);
}

static void apply_accent() {
    accent_a = lv_color_hex(ACCENTS[setting(SET_ACCENT)][0]);
    accent_b = lv_color_hex(ACCENTS[setting(SET_ACCENT)][1]);
    lv_style_set_bg_color(&style_fill, accent_a);
    lv_style_set_bg_grad_color(&style_fill, accent_b);
    lv_style_set_bg_grad_dir(&style_fill, LV_GRAD_DIR_VER);
    lv_style_set_bg_opa(&style_fill, LV_OPA_COVER);
    lv_style_set_text_color(&style_fill, GROUND);
    lv_style_set_text_color(&style_accent_text, accent_a);
    color_halo();
    lv_obj_report_style_change(nullptr);
}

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

static lv_obj_t *accent_box(lv_obj_t *parent, int x, int y, int w, int h, int radius) {
    lv_obj_t *o = box(parent, x, y, w, h, GROUND, radius);
    lv_obj_remove_local_style_prop(o, LV_STYLE_BG_COLOR, 0);
    lv_obj_add_style(o, &style_fill, 0);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent, int x, int y, int w, lv_text_align_t align, const lv_font_t *font, lv_color_t color, const char *text) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_width(l, w);
    lv_obj_set_style_text_align(l, align, 0);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, text);
    return l;
}

static lv_obj_t *caption(lv_obj_t *parent, int y, const char *text) {
    lv_obj_t *l = label(parent, 40, y, 400, LV_TEXT_ALIGN_CENTER, &font_caption, INK3, text);
    lv_obj_set_style_text_letter_space(l, 2, 0);
    return l;
}

static void make_button(lv_obj_t *o, lv_event_cb_t cb, lv_event_code_t code, int value) {
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_opa(o, LV_OPA_60, LV_STATE_PRESSED);
    lv_obj_add_event_cb(o, cb, code, (void *)(intptr_t)value);
}

static lv_obj_t *pill(lv_obj_t *parent, int x, int y, int w, int h) {
    lv_obj_t *o = box(parent, x, y, w, h, SURFACE1, h / 2);
    lv_obj_set_style_border_color(o, HAIRLINE, 0);
    lv_obj_set_style_border_width(o, 1, 0);
    return o;
}

static lv_obj_t *slider(lv_obj_t *parent, int x, int y, int w, int min, int max) {
    lv_obj_t *s = lv_slider_create(parent);
    lv_obj_set_pos(s, x, y);
    lv_obj_set_size(s, w, 10);
    lv_obj_set_ext_click_area(s, 22);
    lv_slider_set_range(s, min, max);
    lv_obj_set_style_bg_color(s, SURFACE2, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, INK, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, INK, LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, 8, LV_PART_KNOB);
    return s;
}

// Anneau de valeur du M5Dial : piste sombre, valeur en dégradé d'accent, bouts ronds.
struct Ring {
    Painted image;  // en premier : paint_ring retrouve l'anneau à partir de l'image
    lv_obj_t *obj;
    float radius, width, start, sweep, value;  // pixels et degrés, value 0..1
    float caps[3][2];                          // centres des bouts ronds : début, fin de piste, fin de valeur
};

static void ring_cap(Ring &r, int cap, float t) {
    float a = (r.start + t * r.sweep) * (float)M_PI / 180;
    r.caps[cap][0] = r.radius * cosf(a);
    r.caps[cap][1] = r.radius * sinf(a);
}

static void FAST paint_ring(const Painted &image, int y, int x1, int x2, uint16_t *out) {
    const Ring &r = *(const Ring *)&image;
    float size = image.dsc.header.w, dy = y + 0.5f - size / 2, half = r.width / 2;
    float inner = (r.radius - half - 1) * (r.radius - half - 1), outer = (r.radius + half + 1) * (r.radius + half + 1);
    uint16_t track = pack(SURFACE2), color = pack(accent_at(y / size));
    const Circle line(r.radius), end(half);
    auto cap = [&](int i, float dx) {
        float cx = dx - r.caps[i][0], cy = dy - r.caps[i][1];
        return eye_edge(end.edge(cx * cx + cy * cy));
    };
    float start = r.start / 360, scale = 360 / r.sweep;
    for (int x = x1; x <= x2; x++) {
        float dx = x + 0.5f - size / 2, d2 = dx * dx + dy * dy;
        if (d2 < inner || d2 > outer) continue;
        float turn = fast_turn(dy, dx) - start;
        if (turn < 0) turn += 1;
        if (turn >= 1) turn -= 1;
        float t = turn * scale, body = eye_edge(fabsf(line.edge(d2)) - half);
        float under = t <= 1 ? body : LV_MAX(cap(0, dx), cap(1, dx));
        uint16_t *p = out + x - x1;
        if (under > 0) *p = blend(*p, track, under);
        if (r.value <= 0) continue;
        float over = t <= r.value ? body : LV_MAX(cap(0, dx), cap(2, dx));
        if (over > 0) *p = blend(*p, color, over);
    }
}

static void ring_begin(Ring &r, lv_obj_t *parent, int cx, int cy, int size, int width, float start, float sweep) {
    int x = cx - size / 2, y = cy - size / 2;
    painted_init(r.image, parent, x, y, size, size);
    r.image.paint = paint_ring;
    r.width = width;
    r.radius = size / 2.0f - r.width / 2 - 1;
    r.start = start;
    r.sweep = sweep;
    for (int i = 0; i < 3; i++) ring_cap(r, i, i == 1);
    r.obj = lv_image_create(parent);
    lv_image_set_src(r.obj, &r.image);
    lv_obj_set_pos(r.obj, x, y);
}

static void ring_set(Ring &r, float value) {
    value = LV_CLAMP(0.0f, value, 1.0f);
    if (fabsf(value - r.value) < 0.002f) return;  // moins d'un pixel
    r.value = value;
    ring_cap(r, 2, value);
    lv_obj_invalidate(r.obj);
}

// lv_label_set_text redessine et relance le défilement même à texte égal.
static void set_text(lv_obj_t *l, const char *text) {
    if (strcmp(lv_label_get_text(l), text) != 0) lv_label_set_text(l, text);
}

// ---------- Musique ----------

static lv_obj_t *music_caption, *title_label, *artist_label, *play_icon, *elapsed_label, *left_label;
static lv_obj_t *volume_slider, *volume_label;
static Ring progress_ring;

static void show_volume(int percent) {
    char text[8] = "--";
    if (percent >= 0) snprintf(text, sizeof(text), "%d %%", percent);
    set_text(volume_label, text);
}

static void on_media_button(lv_event_t *e) { media_command((MediaCommand)(intptr_t)lv_event_get_user_data(e)); }

static void on_volume(lv_event_t *e) {
    int value = lv_slider_get_value(volume_slider);
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) show_volume(value);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) media_set_volume(value / 100.0f);
}

static lv_obj_t *media_icon(lv_obj_t *button, lv_color_t color, const char *icon) {
    lv_obj_t *l = lv_label_create(button);
    lv_obj_set_style_text_font(l, &font_icons, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, icon);
    lv_obj_center(l);
    return l;
}

static void build_music(lv_obj_t *p) {
    music_caption = caption(p, 18, "");
    lv_obj_add_style(music_caption, &style_accent_text, LV_STATE_CHECKED);
    title_label = label(p, 40, 38, 400, LV_TEXT_ALIGN_CENTER, &font_32, INK, "");
    lv_label_set_long_mode(title_label, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    artist_label = label(p, 40, 84, 400, LV_TEXT_ALIGN_CENTER, &font_18, INK2, "");
    lv_label_set_long_mode(artist_label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(artist_label, 26);

    ring_begin(progress_ring, p, 240, 186, 134, 7, -90, 360);
    lv_obj_t *play = accent_box(p, 188, 134, 104, 104, LV_RADIUS_CIRCLE);
    make_button(play, on_media_button, LV_EVENT_CLICKED, CMD_TOGGLE);
    play_icon = media_icon(play, GROUND, ICON_PLAY);
    lv_obj_t *previous = pill(p, 80, 146, 80, 80);
    make_button(previous, on_media_button, LV_EVENT_CLICKED, CMD_PREVIOUS);
    media_icon(previous, INK2, ICON_PREVIOUS);
    lv_obj_t *next = pill(p, 320, 146, 80, 80);
    make_button(next, on_media_button, LV_EVENT_CLICKED, CMD_NEXT);
    media_icon(next, INK2, ICON_NEXT);
    elapsed_label = label(p, 14, 175, 62, LV_TEXT_ALIGN_CENTER, &font_18, INK3, "");
    left_label = label(p, 399, 175, 60, LV_TEXT_ALIGN_CENTER, &font_18, INK3, "");

    label(p, 40, 273, 80, LV_TEXT_ALIGN_LEFT, &font_18, INK2, "Volume");
    volume_slider = slider(p, 130, 281, 230, 0, 100);
    lv_obj_add_event_cb(volume_slider, on_volume, LV_EVENT_ALL, nullptr);
    volume_label = label(p, 376, 273, 64, LV_TEXT_ALIGN_RIGHT, &font_18, INK, "--");
}

static void show_time(lv_obj_t *l, const char *sign, int seconds) {
    char text[16];
    snprintf(text, sizeof(text), "%s%d:%02d", sign, seconds / 60, seconds % 60);
    set_text(l, text);
}

static void update_music(uint32_t now) {
    if (!media.connected) {
        set_text(music_caption, "AUCUN TÉLÉPHONE");
        set_text(title_label, "En attente de l'iPhone");
        set_text(artist_label, "Réglages > Bluetooth > Mirette");
    } else {
        set_text(music_caption, media.playing ? "EN LECTURE" : "EN PAUSE");
        set_text(title_label, media.title[0] ? media.title : "Aucune musique");
        set_text(artist_label, media.artist);
    }
    lv_obj_set_state(music_caption, LV_STATE_CHECKED, media.playing);
    set_text(play_icon, media.playing ? ICON_PAUSE : ICON_PLAY);

    if (media.duration > 0) {
        float t = media.elapsed + (media.playing ? media.rate * (now - media.stamp) / 1000.0f : 0);
        t = LV_CLAMP(0.0f, t, media.duration);
        ring_set(progress_ring, t / media.duration);
        show_time(elapsed_label, "", (int)t);
        show_time(left_label, "-", (int)(media.duration - t));
    } else {
        ring_set(progress_ring, 0);
        set_text(elapsed_label, "");
        set_text(left_label, "");
    }

    bool usable = media.connected && media.volume >= 0;
    lv_obj_set_state(volume_slider, LV_STATE_DISABLED, !usable);
    if (!lv_slider_is_dragged(volume_slider)) {
        int percent = usable ? (int)lroundf(media.volume * 100) : 0;
        lv_slider_set_value(volume_slider, percent, LV_ANIM_OFF);
        show_volume(usable ? percent : -1);
    }
}

// ---------- Son ----------

static float levels[AUDIO_BANDS];  // niveaux lissés, partagés par le spectre et les yeux
static float sound_db = NAN, pulse;  // pulse : 1 sur un coup de grave, puis retombe
static bool hearing;

// Sans micro : l'iPhone n'envoie pas le son, on invente un rythme pendant la lecture.
static float simulated_level(int band, uint32_t now) {
    if (!media.playing) return 0;
    float t = now / 1000.0f, low = 1 - band / (float)AUDIO_BANDS;
    float beat = expf(-6 * fmodf(t, 0.5f)) * low * low;
    float wave = 0.5f + 0.5f * sinf(t * (2.1f + band * 0.37f) + band * 1.7f);
    return LV_MIN(1.0f, 0.10f + 0.55f * beat + 0.45f * wave * (0.4f + 0.6f * low));
}

static void update_sound(uint32_t now) {
    static float bass_average;
    float raw[AUDIO_BANDS];
    hearing = mic_read(&sound_db, raw);
    if (!hearing) {
        sound_db = NAN;
        for (int i = 0; i < AUDIO_BANDS; i++) raw[i] = simulated_level(i, now);
    }
    float bass = (raw[0] + raw[1] + raw[2] + raw[3]) / 4;
    pulse = LV_MAX(pulse * powf(0.82f, step33), LV_CLAMP(0.0f, (bass - bass_average) * 2.4f, 1.0f));
    bass_average += (bass - bass_average) * ease(0.06f);
    float rise = ease(0.6f), fall = ease(0.2f);
    for (int i = 0; i < AUDIO_BANDS; i++) levels[i] += (raw[i] - levels[i]) * (raw[i] > levels[i] ? rise : fall);
}

// ---------- Spectre ----------

// Une seule image pour les 20 barres : autant d'objets LVGL obligeaient à redessiner toute la page.
static const int BAR_W = 12, BAR_STEP = 20, BAR_MAX = 208, SPECTRUM_X = 44, SPECTRUM_Y = 44, SPECTRUM_H = 224;
static lv_obj_t *spectrum_obj, *spectrum_note;
static Painted spectrum_image;
static float peak_levels[AUDIO_BANDS];

static void FAST paint_spectrum(const Painted &, int y, int x1, int x2, uint16_t *out) {
    const float R = BAR_W / 2.0f, middle = y + 0.5f;
    uint16_t dot = pack(INK);
    auto span = [&](float cx, float half, uint16_t color) {
        for (int x = LV_MAX(x1, (int)(cx - half - 1)); x <= LV_MIN(x2, (int)(cx + half + 1)); x++) {
            float cover = LV_MIN(1.0f, half + 0.5f - fabsf(x + 0.5f - cx));
            if (cover > 0) out[x - x1] = blend(out[x - x1], color, cover);
        }
    };
    for (int i = 0; i < AUDIO_BANDS; i++) {
        float cx = i * BAR_STEP + R, h = BAR_W + levels[i] * (BAR_MAX - BAR_W), top = SPECTRUM_H - h;
        float bend = LV_MAX(top + R - middle, middle - (SPECTRUM_H - R));  // dans un bout rond si positif
        if (middle > top) span(cx, bend > 0 ? sqrtf(LV_MAX(0.0f, R * R - bend * bend)) : R, pack(accent_at((middle - top) / h)));
        float d = middle - (SPECTRUM_H - BAR_W - 9 - peak_levels[i] * (BAR_MAX - BAR_W));
        if (fabsf(d) < 3) span(cx, sqrtf(9 - d * d), dot);
    }
}

static void build_spectrum(lv_obj_t *p) {
    caption(p, 18, "SPECTRE");
    painted_init(spectrum_image, p, SPECTRUM_X, SPECTRUM_Y, (AUDIO_BANDS - 1) * BAR_STEP + BAR_W, SPECTRUM_H);
    spectrum_image.paint = paint_spectrum;
    spectrum_obj = lv_image_create(p);
    lv_image_set_src(spectrum_obj, &spectrum_image);
    lv_obj_set_pos(spectrum_obj, SPECTRUM_X, SPECTRUM_Y);
    spectrum_note = label(p, 40, 282, 400, LV_TEXT_ALIGN_CENTER, &font_18, INK3, "");
}

static void update_spectrum() {
    set_text(spectrum_note, hearing ? "En direct du micro" : "Animation simulée, sans micro");
    for (int i = 0; i < AUDIO_BANDS; i++) peak_levels[i] = LV_MAX(levels[i], peak_levels[i] - 0.012f * step33);
    lv_obj_invalidate(spectrum_obj);
}

// ---------- Décibels ----------

static const int DB_MIN = 30, DB_MAX = 120, DB_LOUD = 85;
static lv_obj_t *db_value, *db_note;
static Ring db_ring;
static float db_peak = 0;

static void build_decibels(lv_obj_t *p) {
    ring_begin(db_ring, p, 240, 172, 286, 12, 145, 250);
    caption(p, 76, "DÉCIBELS");
    db_value = label(p, 110, 110, 260, LV_TEXT_ALIGN_CENTER, &font_110, INK, "--");
    db_note = label(p, 120, 226, 240, LV_TEXT_ALIGN_CENTER, &font_18, INK3, "Micro non branché");
    label(p, 92, 270, 60, LV_TEXT_ALIGN_CENTER, &font_18, INK3, "30");
    label(p, 328, 270, 60, LV_TEXT_ALIGN_CENTER, &font_18, INK3, "120");
}

static void update_decibels(float db) {
    if (isnan(db)) {
        set_text(db_value, "--");
        set_text(db_note, "Micro non branché");
        ring_set(db_ring, 0);
        return;
    }
    db_peak = LV_MAX(db_peak, db);
    char text[32];
    snprintf(text, sizeof(text), "%d", (int)lroundf(db));
    set_text(db_value, text);
    lv_obj_set_style_text_color(db_value, db >= DB_LOUD ? NEGATIVE : INK, 0);
    snprintf(text, sizeof(text), "Maximum %d dB", (int)lroundf(db_peak));
    set_text(db_note, text);
    ring_set(db_ring, (db - DB_MIN) / (DB_MAX - DB_MIN));
}

// ---------- Compagnon ----------

static const int EYES_X = 20, EYES_Y = 30, EYES_W = 440, EYES_H = 260;
static const uint32_t NAP_AFTER_MS = 60000;
static lv_obj_t *eyes_obj;
static Painted eyes_image;
static Eye eyes[2];
static Mood mood = MOOD_NEUTRAL, reaction = MOOD_NEUTRAL;
static uint32_t reaction_until = 0, next_blink = 2000, next_look = 1500, next_whim = 9000, last_event = 0;
// L'effet intérieur suit l'humeur. Avec des pupilles, la musique y fait des ondes plutôt que des barres.
static const EyeEffect EFFECTS[MOODS] = {FX_SHEEN, FX_HEART, FX_RIPPLE, FX_SHEEN, FX_SPIRAL, FX_NONE, FX_BARS};
static EyeEffect effect = FX_NONE;
static float effect_amount;
static uint32_t last_pet = 0;
static int pets = 0;
static Bond bond;
static uint32_t rewarded_at = 0;
static float face_x, face_y;  // centre du visage dans l'image, en pixels
static Face face = FACES[MOOD_NEUTRAL];
int ui_mood() { return mood; }
static float look_x, look_y, goal_x, goal_y, openness = 1;

static void react(Mood m, uint32_t ms) {
    reaction = m;
    reaction_until = lv_tick_get() + ms;
    last_event = lv_tick_get();
}

// Une caresse le rend content ; insister le fait bouder.
static void on_pet(lv_event_t *) {
    pets = lv_tick_get() - last_pet < 1500 ? pets + 1 : 1;
    last_pet = lv_tick_get();
    react(pets >= 4 ? MOOD_GRUMPY : MOOD_HAPPY, 2500);
    if (pets == 4) bond.add(-3);
    else if (pets == 1 && (!rewarded_at || lv_tick_get() - rewarded_at > 60000)) {  // une caresse par minute compte
        bond.add(2);
        rewarded_at = lv_tick_get();
    }
}

static int current_outfit() {
    int outfit = setting(SET_OUTFIT);
    if (outfit != OUTFIT_SEASON) return outfit;
    return clock_known ? season_outfit(clock_time) : OUTFIT_NONE;
}

// La tenue ne change pas d'une image à l'autre : dessinée une fois, puis posée au bon endroit.
// Quelques lignes à la fois : en entier, elle fige l'écran jusqu'à une demi-seconde.
static const int SPRITE_W = 440, SPRITE_H = 312, SPRITE_X = 220, SPRITE_Y = 170;  // centre du visage dans l'image
static struct {
    uint16_t *color;
    uint8_t *cover;  // 0..32
    int16_t first[SPRITE_H], last[SPRITE_H];
    int left, right, top, bottom;  // autour du centre du visage
    int outfit = OUTFIT_NONE, accent = -1, next = 0;  // next : prochaine ligne à dessiner
} sprite;

static void build_sprite() {
    int outfit = current_outfit();
    if (sprite.outfit != outfit || sprite.accent != setting(SET_ACCENT)) {
        sprite.outfit = outfit;
        sprite.accent = setting(SET_ACCENT);
        sprite.next = 0;
        sprite.left = sprite.top = 1000;
        sprite.right = sprite.bottom = -1000;
        for (int16_t &x : sprite.last) x = -1;
    }
    if (outfit == OUTFIT_NONE) return;
    if (!sprite.color) {
        sprite.color = (uint16_t *)lv_malloc(SPRITE_W * SPRITE_H * 2);
        sprite.cover = (uint8_t *)lv_malloc(SPRITE_W * SPRITE_H);
        LV_ASSERT_MALLOC(sprite.color && sprite.cover);
    }
    for (int end = LV_MIN(SPRITE_H, sprite.next + 6); sprite.next < end; sprite.next++) {
        int y = sprite.next;
        uint16_t accent_color = pack(accent_at(y / (float)SPRITE_H));
        sprite.first[y] = SPRITE_W;
        for (int x = 0; x < SPRITE_W; x++) {
            uint32_t color = 0;
            int cover = (int)(outfit_cover(outfit, x - SPRITE_X, y - SPRITE_Y, &color) * 32);
            sprite.cover[y * SPRITE_W + x] = cover;
            if (!cover) continue;
            sprite.color[y * SPRITE_W + x] = color == OUTFIT_ACCENT ? accent_color : pack(lv_color_hex(color));
            sprite.first[y] = LV_MIN(sprite.first[y], x);
            sprite.last[y] = x;
        }
        if (sprite.last[y] < 0) continue;
        sprite.left = LV_MIN(sprite.left, sprite.first[y] - SPRITE_X);
        sprite.right = LV_MAX(sprite.right, sprite.last[y] - SPRITE_X);
        sprite.top = LV_MIN(sprite.top, y - SPRITE_Y);
        sprite.bottom = y - SPRITE_Y;
    }
}

static void FAST paint_outfit(int y, int x1, int x2, uint16_t *out) {
    int row = y - (int)lroundf(face_y) + SPRITE_Y, shift = SPRITE_X - (int)lroundf(face_x);
    if (row < 0 || row >= SPRITE_H) return;
    const uint16_t *color = sprite.color + row * SPRITE_W + shift;
    const uint8_t *cover = sprite.cover + row * SPRITE_W + shift;
    for (int x = LV_MAX(x1, sprite.first[row] - shift); x <= LV_MIN(x2, sprite.last[row] - shift); x++) {
        if (!cover[x]) continue;
        // Les yeux assombris par un effet laisseraient voir les oreilles à travers
        bool hidden = false;
        if (sprite.outfit == OUTFIT_EARS)
            for (const Eye &e : eyes) hidden |= box_distance(x - e.cx, y - e.cy, e.w / 2, e.h / 2, LV_MIN(e.r, LV_MIN(e.w, e.h) / 2)) < 0;
        if (!hidden) out[x - x1] = cover[x] == 32 ? color[x] : blend(out[x - x1], color[x], cover[x] / 32.0f);
    }
}

static EyePainter eye_painters[2] = {EyePainter(eyes[0]), EyePainter(eyes[1])};

static void FAST paint_eyes(const Painted &, int y, int x1, int x2, uint16_t *out) {
    uint16_t white_color = pack(INK);
    if (sprite.outfit == OUTFIT_EARS) paint_outfit(y, x1, x2, out);  // derrière les yeux
    for (const EyePainter &painter : eye_painters) {
        const Eye &e = painter.e;
        if (fabsf(y - e.cy) > e.h / 2 + 1) continue;
        uint16_t color = pack(accent_at((y - e.cy) / e.h + 0.5f));
        painter.row(y, x1, x2, [&](int x, float cover, float white) {
            uint16_t *p = out + x - x1;
            *p = cover >= 1 ? color : blend(*p, color, cover);
            if (white > 0) *p = blend(*p, white_color, white);
        });
    }
    if (sprite.outfit != OUTFIT_NONE && sprite.outfit != OUTFIT_EARS) paint_outfit(y, x1, x2, out);
}

// Ne redessine que la place occupée par le visage, avant et maintenant.
static void refresh_face() {
    static lv_area_t before = {0, 0, EYES_W - 1, EYES_H - 1};
    lv_area_t now = {EYES_W, EYES_H, 0, 0};
    for (int i = 0; i < 2; i++) {
        const Eye &e = eyes[i];
        eye_painters[i] = EyePainter(e);
        now.x1 = LV_MIN(now.x1, (int)(e.cx - e.w / 2) - 2);
        now.x2 = LV_MAX(now.x2, (int)(e.cx + e.w / 2) + 2);
        now.y1 = LV_MIN(now.y1, (int)(e.cy - e.h / 2) - 2);
        now.y2 = LV_MAX(now.y2, (int)(e.cy + e.h / 2) + 2);
    }
    if (sprite.outfit != OUTFIT_NONE) {
        now.x1 = LV_MIN(now.x1, (int)face_x + sprite.left - 2);
        now.x2 = LV_MAX(now.x2, (int)face_x + sprite.right + 2);
        now.y1 = LV_MIN(now.y1, (int)face_y + sprite.top - 2);
        now.y2 = LV_MAX(now.y2, (int)face_y + sprite.bottom + 2);
    }
    lv_area_t dirty = {LV_MIN(now.x1, before.x1), LV_MIN(now.y1, before.y1), LV_MAX(now.x2, before.x2), LV_MAX(now.y2, before.y2)}, place;
    before = now;
    lv_obj_get_coords(eyes_obj, &place);
    lv_area_move(&dirty, place.x1, place.y1);
    lv_obj_invalidate_area(eyes_obj, &dirty);
}

static void build_companion(lv_obj_t *p) {
    painted_init(eyes_image, p, EYES_X, EYES_Y, EYES_W, EYES_H);
    eyes_image.paint = paint_eyes;
    eyes_obj = lv_image_create(p);
    lv_image_set_src(eyes_obj, &eyes_image);
    lv_obj_set_pos(eyes_obj, EYES_X, EYES_Y);
    lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(p, on_pet, LV_EVENT_SHORT_CLICKED, nullptr);
}

static bool is_night() {
    int mode = setting(SET_NIGHT_MODE);
    return mode == 2 || (mode == 1 && clock_known && night_hour(clock_time.hour, setting(SET_NIGHT_FROM), setting(SET_NIGHT_TO)));
}

static void choose_mood(uint32_t now) {
    if (now < reaction_until) mood = reaction;
    else if (media.playing) mood = MOOD_DANCE;
    else if (now - last_event > (setting(SET_BOND) && is_night() ? NAP_AFTER_MS / 3 : NAP_AFTER_MS)) mood = MOOD_SLEEPY;
    else mood = MOOD_NEUTRAL;
    if (mood == MOOD_NEUTRAL && now > next_whim) {
        next_whim = now + lv_rand(7000, 14000);
        // Sans react() : une lubie ne le tient pas éveillé. La nuit il bâille, et très attaché il sourit tout seul.
        bool smiles = setting(SET_BOND) && bond.level() >= 2 && lv_rand(0, 2) == 0;
        reaction = setting(SET_BOND) && is_night() ? MOOD_SLEEPY : smiles ? MOOD_HAPPY : MOOD_CURIOUS;
        reaction_until = now + 1800;
    }
}

static void update_companion(uint32_t now) {
    choose_mood(now);
    if (now > next_look) {
        goal_x = (float)lv_rand(0, 72) - 36;
        goal_y = (float)lv_rand(0, 36) - 18;
        next_look = now + lv_rand(900, 3500);
    }
    bool still = mood == MOOD_HAPPY || mood == MOOD_SLEEPY || mood == MOOD_SURPRISED || mood == MOOD_GRUMPY;
    look_x += ((still ? 0 : goal_x) - look_x) * ease(0.25f);
    look_y += ((still ? 0 : goal_y) - look_y) * ease(0.25f);

    Face aim = FACES[mood];
    if (mood == MOOD_NEUTRAL && setting(SET_BOND)) {  // timide : paupières basses ; attaché : début de sourire
        aim.lid = bond.level() == 0 ? 0.22f : 0;
        aim.cheek = bond.level() >= 2 ? 0.1f : 0;
    }
    const float *to = &aim.width;
    float *from = &face.width;
    for (unsigned i = 0; i < sizeof(Face) / sizeof(float); i++) from[i] += (to[i] - from[i]) * ease(0.28f);

    bool blinking = now > next_blink && mood != MOOD_HAPPY && mood != MOOD_SLEEPY;
    if (now > next_blink + 130) next_blink = now + lv_rand(1800, 5000);
    openness += ((blinking ? 0.05f : 1.0f) - openness) * ease(0.55f);

    EyeEffect wished = mood == MOOD_DANCE && setting(SET_EYES) == EYES_PUPIL ? FX_RIPPLE : EFFECTS[mood];
    if (wished != effect) effect_amount -= 0.2f * step33;  // l'ancien effet s'efface avant le nouveau
    if (effect_amount <= 0) effect = wished;
    if (wished == effect) effect_amount = LV_MIN(1.0f, effect_amount + 0.2f * step33);

    float energy = 0;
    for (float level : levels) energy += level / AUDIO_BANDS;
    bool dancing = mood == MOOD_DANCE;
    float beat = now / 1000.0f * 2 * (float)M_PI;
    float sway = dancing ? sinf(beat * 0.5f) * LV_MIN(1.0f, 0.3f + energy) : 0, bump = dancing ? pulse : 0;
    float breath = mood == MOOD_SLEEPY ? 5 * sinf(beat * 0.25f) : 0;
    const EyeShape &shape = EYE_SHAPES[setting(SET_EYES)];
    static float drop;
    drop += (OUTFIT_DROP[current_outfit()] - drop) * ease(0.25f);
    face_x = EYES_W / 2 + look_x * 0.6f + sway * 12;
    face_y = EYES_H / 2 + drop + look_y * 0.6f + breath - 10 * bump;
    for (int i = 0; i < 2; i++) {
        Eye &e = eyes[i];
        float side = i ? 1 : -1, scale = 1 + side * face.uneven;
        e.side = (int)side;
        e.w = shape.w * face.width * scale * (1 + 0.06f * bump);
        e.h = LV_MAX(8.0f, shape.h * face.height * scale * openness * (1 + 0.16f * bump));
        e.r = shape.r * scale * LV_MAX(face.width, face.height);
        e.cx = EYES_W / 2 + side * 84 + look_x + sway * 12;
        e.cy = EYES_H / 2 + drop + look_y - side * sway * 9 + breath - 10 * bump;
        e.lid = face.lid;
        e.tilt = face.tilt;
        e.cheek = face.cheek;
        e.pupil_r = setting(SET_EYES) == EYES_PUPIL && effect != FX_HEART && effect != FX_SPIRAL ? 30 * scale * (1 + 0.5f * bump) : 0;
        e.pupil_x = look_x * 0.42f;
        e.pupil_y = look_y * 0.7f + face.lid * 26 - face.cheek * 26;
        e.effect = effect;
        e.amount = LV_CLAMP(0.0f, effect_amount, 1.0f);
        e.time = now % 600000 / 1000.0f;
        for (int b = 0; b < EYE_BARS; b++) {  // les graves au milieu du visage, les aigus vers l'extérieur
            const float *group = levels + (i ? b : EYE_BARS - 1 - b) * (AUDIO_BANDS / EYE_BARS);
            e.bars[b] = LV_MIN(0.96f, 0.12f + 1.2f * (group[0] + group[1] + group[2] + group[3]) / 4);
        }
    }
    refresh_face();
}

// Le lien se garde d'un trajet à l'autre. shortcut: jusqu'à 5 minutes perdues si le contact est coupé entre deux
// sauvegardes, c'est voulu pour ménager la mémoire flash.
static void update_bond(uint32_t now) {
    static uint32_t minute_at = 0;
    static int minutes = 0, saved = -1, saved_day = -1;
    if (!setting(SET_BOND)) return;
    if (saved < 0) {
        saved = bond.points;
        saved_day = bond.last_day;
    }
    if (clock_known && day_number(clock_time) != bond.last_day) bond.see(day_number(clock_time));
    if (now - minute_at >= 60000) {
        minute_at = now;
        minutes++;
        if (media.playing) bond.add(1);
    }
    if (bond.last_day != saved_day || (minutes >= 5 && bond.points != saved)) {
        minutes = 0;
        pref_set("lien", saved = bond.points);
        pref_set("jour", saved_day = bond.last_day);
    }
}

// ---------- LED ----------

static const char *const LED_STATES[] = {"Barre non reliée", "Recherche de la barre", "Barre connectée"};
static lv_obj_t *led_dot, *led_label, *led_power, *led_power_label, *led_marks[9], *led_hue, *led_level;

static void show_leds() {
    LedStatus state = led_status();
    set_text(led_label, LED_STATES[state]);
    lv_obj_set_style_bg_color(led_dot, state == LED_CONNECTED ? POSITIVE : INK3, 0);
    bool on = setting(SET_LED_ON);
    set_text(led_power_label, on ? "Allumées" : "Éteintes");
    lv_obj_set_style_border_color(led_power, on ? INK : HAIRLINE, 0);
    lv_obj_set_style_border_width(led_power, on ? 3 : 1, 0);
    for (int i = 0; i < 9; i++) lv_obj_set_style_border_opa(led_marks[i], i == setting(SET_LED_COLOR) ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(led_hue, lv_color_hex(hue_color(setting(SET_LED_HUE))), LV_PART_KNOB);
    if (!lv_slider_is_dragged(led_hue)) lv_slider_set_value(led_hue, setting(SET_LED_HUE), LV_ANIM_OFF);
    if (!lv_slider_is_dragged(led_level)) lv_slider_set_value(led_level, setting(SET_LED_LEVEL), LV_ANIM_OFF);
}

static void on_led_color(lv_event_t *e) {
    setting_set(SET_LED_COLOR, (int)(intptr_t)lv_event_get_user_data(e));
    show_leds();
}

static void on_led_power(lv_event_t *) {
    setting_set(SET_LED_ON, !setting(SET_LED_ON));
    show_leds();
}

// La barre suit le doigt, mais on n'enregistre qu'au relâcher.
static void on_led_slider(lv_event_t *e) {
    static int before_color, before;
    SettingId id = (SettingId)(intptr_t)lv_event_get_user_data(e);
    int value = lv_slider_get_value((lv_obj_t *)lv_event_get_target(e));
    switch (lv_event_get_code(e)) {
        case LV_EVENT_PRESSED:
            before = setting(id);
            before_color = setting(SET_LED_COLOR);
            break;
        case LV_EVENT_VALUE_CHANGED:
            setting_preview(id, value);
            if (id == SET_LED_HUE) setting_preview(SET_LED_COLOR, LED_FREE);
            show_leds();
            break;
        case LV_EVENT_RELEASED:
            setting_set(id, value);
            setting_set(SET_LED_COLOR, setting(SET_LED_COLOR));
            break;
        case LV_EVENT_PRESS_LOST:  // c'était un changement de page
            setting_preview(id, before);
            setting_preview(SET_LED_COLOR, before_color);
            break;
        default: break;
    }
}

static void build_leds(lv_obj_t *p) {
    caption(p, 18, "LED");
    lv_obj_t *chip = pill(p, 24, 48, 270, 52);
    led_dot = box(chip, 18, 20, 10, 10, INK3, LV_RADIUS_CIRCLE);
    led_label = label(chip, 40, 13, 226, LV_TEXT_ALIGN_LEFT, &font_18, INK2, "");
    led_power = pill(p, 306, 48, 136, 52);
    make_button(led_power, on_led_power, LV_EVENT_CLICKED, 0);
    led_power_label = label(led_power, 0, 0, 130, LV_TEXT_ALIGN_CENTER, &font_18, INK, "");
    lv_obj_center(led_power_label);
    for (int i = 0; i < 9; i++) {
        lv_obj_t *mark = led_marks[i] = box(p, 20 + i * 47, 120, 46, 46, GROUND, LV_RADIUS_CIRCLE);
        lv_obj_set_style_bg_opa(mark, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_color(mark, INK, 0);
        lv_obj_set_style_border_width(mark, 3, 0);
        make_button(mark, on_led_color, LV_EVENT_CLICKED, i);
        lv_obj_center(box(mark, 0, 0, 34, 34, lv_color_hex(LED_COLORS[i]), LV_RADIUS_CIRCLE));
    }
    label(p, 24, 194, 100, LV_TEXT_ALIGN_LEFT, &font_18, INK2, "Teinte");
    led_hue = slider(p, 140, 202, 290, 0, 359);
    static lv_grad_dsc_t rainbow;
    rainbow.dir = LV_GRAD_DIR_HOR;
    rainbow.stops_count = 7;
    for (int i = 0; i < 7; i++) rainbow.stops[i] = {lv_color_hex(hue_color(i * 60 % 360)), LV_OPA_COVER, (uint8_t)(i * 255 / 6)};
    lv_obj_set_style_bg_grad(led_hue, &rainbow, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(led_hue, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_border_color(led_hue, INK, LV_PART_KNOB);
    lv_obj_set_style_border_width(led_hue, 3, LV_PART_KNOB);
    lv_obj_add_event_cb(led_hue, on_led_slider, LV_EVENT_ALL, (void *)SET_LED_HUE);
    label(p, 24, 252, 110, LV_TEXT_ALIGN_LEFT, &font_18, INK2, "Intensité");
    led_level = slider(p, 140, 260, 290, 5, 100);
    lv_obj_add_event_cb(led_level, on_led_slider, LV_EVENT_ALL, (void *)SET_LED_LEVEL);
    show_leds();
}

// ---------- Réglages ----------

// Quatre onglets de trois lignes. Les réglages plus rares ne sont que dans la page web.
static const char *const TAB_NAMES[] = {"Style", "Écran", "iPhone", "Options"};
static const SettingId TAB_ROWS[4][3] = {{SET_ACCENT, SET_EYES, SET_OUTFIT}, {SET_DAY, SET_NIGHT_MODE, SET_NIGHT}, {SET_CLOCK, SET_CALLS, SET_NOTIFS}, {SET_MIC, SET_BOND, SET_LED}};
static const int OPT_X = 150;

struct Row {
    lv_obj_t *choices[6];
    int count;
    lv_obj_t *slider, *value;  // curseur, ou valeur seule entre deux flèches
};
static lv_obj_t *tabs[4], *tab_buttons[4];
static Row rows[SETTING_COUNT];
static int tab = 0, shown_brightness = -1;

static void layout_dots();

static void update_brightness() {
    int wanted = setting(is_night() ? SET_NIGHT : SET_DAY);
    if (wanted != shown_brightness) brightness_show(shown_brightness = wanted);
}

static void show_row(SettingId id) {
    Row &r = rows[id];
    int value = setting(id);
    char text[32];
    for (int i = 0; i < r.count; i++) {
        bool chosen = i == value;
        lv_obj_set_style_border_color(r.choices[i], chosen ? INK : HAIRLINE, 0);
        lv_obj_set_style_border_width(r.choices[i], chosen ? 3 : 1, 0);
        if (id == SET_ACCENT) lv_obj_set_style_border_opa(r.choices[i], chosen ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }
    if (r.slider) lv_slider_set_value(r.slider, value, LV_ANIM_OFF);
    if (!r.value) return;
    if (r.slider) snprintf(text, sizeof(text), "%d %%", value);
    else setting_name(id, value, text, sizeof(text));
    set_text(r.value, text);
}

static void change(SettingId id, int value) {
    if (!setting_set(id, value)) return;
    if (id == SET_ACCENT) apply_accent();
    if (id == SET_MIC) mic_enable(value);
    if (id == SET_LED) {
        led_enable(value);
        layout_dots();
    }
    show_row(id);
    update_brightness();
}

static void on_choice(lv_event_t *e) {
    int packed = (int)(intptr_t)lv_event_get_user_data(e);
    change((SettingId)(packed >> 8), packed & 255);
}

static void on_step(lv_event_t *e) {
    int packed = (int)(intptr_t)lv_event_get_user_data(e);
    SettingId id = (SettingId)(packed >> 8);
    int count = SETTINGS[id].max + 1;
    change(id, (setting(id) + (packed & 1 ? 1 : count - 1)) % count);
}

static void on_brightness(lv_event_t *e) {
    SettingId id = (SettingId)(intptr_t)lv_event_get_user_data(e);
    int value = lv_slider_get_value(rows[id].slider);
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_VALUE_CHANGED) {
        lv_label_set_text_fmt(rows[id].value, "%d %%", value);
        brightness_show(shown_brightness = value);  // aperçu, même si c'est le réglage de l'autre moment
    }
    if (code == LV_EVENT_RELEASED) change(id, value);
    if (code == LV_EVENT_PRESS_LOST) show_row(id);  // c'était un changement de page
}

static void show_tab(int chosen) {
    tab = chosen;
    for (int i = 0; i < 4; i++) {
        lv_obj_set_flag(tabs[i], LV_OBJ_FLAG_HIDDEN, i != tab);
        lv_obj_set_style_bg_color(tab_buttons[i], i == tab ? INK : SURFACE1, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(tab_buttons[i], 0), i == tab ? GROUND : INK2, 0);
    }
}

static void on_tab(lv_event_t *e) { show_tab((int)(intptr_t)lv_event_get_user_data(e)); }

static lv_obj_t *arrow(lv_obj_t *parent, int x, int y, SettingId id, int forward) {
    lv_obj_t *b = pill(parent, x, y, 60, 56);
    make_button(b, on_step, LV_EVENT_CLICKED, id << 8 | forward);
    media_icon(b, INK2, forward ? ICON_RIGHT : ICON_LEFT);
    return b;
}

static void build_row(lv_obj_t *p, SettingId id, int y) {  // y : milieu de la ligne
    Row &r = rows[id];
    label(p, 24, y - 13, 124, LV_TEXT_ALIGN_LEFT, &font_18, INK2, SETTINGS[id].label);
    int options = SETTINGS[id].max + 1;
    if (id == SET_ACCENT) {
        for (int i = 0; i < ACCENT_COUNT; i++) {
            lv_obj_t *mark = r.choices[r.count++] = box(p, OPT_X + i * 49, y - 23, 46, 46, GROUND, LV_RADIUS_CIRCLE);
            lv_obj_set_style_bg_opa(mark, LV_OPA_TRANSP, 0);
            make_button(mark, on_choice, LV_EVENT_CLICKED, id << 8 | i);
            lv_obj_t *disc = box(mark, 0, 0, 34, 34, lv_color_hex(ACCENTS[i][0]), LV_RADIUS_CIRCLE);
            lv_obj_set_style_bg_grad_color(disc, lv_color_hex(ACCENTS[i][1]), 0);
            lv_obj_set_style_bg_grad_dir(disc, LV_GRAD_DIR_VER, 0);
            lv_obj_center(disc);
        }
    } else if (!SETTINGS[id].names) {
        r.slider = slider(p, OPT_X + 8, y - 5, 206, SETTINGS[id].min, SETTINGS[id].max);
        r.value = label(p, 380, y - 13, 62, LV_TEXT_ALIGN_RIGHT, &font_18, INK, "");
        lv_obj_add_event_cb(r.slider, on_brightness, LV_EVENT_ALL, (void *)id);
    } else if (options > 3) {
        arrow(p, OPT_X, y - 28, id, 0);
        arrow(p, 380, y - 28, id, 1);
        r.value = label(p, OPT_X + 64, y - 13, 162, LV_TEXT_ALIGN_CENTER, &font_18, INK, "");
    } else {
        int width = (290 - (options - 1) * 6) / options;
        for (int i = 0; i < options; i++) {
            lv_obj_t *b = r.choices[r.count++] = pill(p, OPT_X + i * (width + 6), y - 28, width, 56);
            make_button(b, on_choice, LV_EVENT_CLICKED, id << 8 | i);
            if (id == SET_EYES) {
                const EyeShape &shape = EYE_SHAPES[i];
                for (int side = -1; side <= 1; side += 2) {
                    lv_obj_t *eye = accent_box(b, 0, 0, (int)(shape.w / 5.4f), (int)(shape.h / 5.4f), (int)(shape.r / 5.4f));
                    lv_obj_align(eye, LV_ALIGN_CENTER, side * 16, 0);
                    if (i == EYES_PUPIL) lv_obj_center(box(eye, 0, 0, 11, 11, GROUND, LV_RADIUS_CIRCLE));
                }
                continue;
            }
            char name[24];
            setting_name(id, i, name, sizeof(name));
            lv_obj_center(label(b, 0, 0, width - 6, LV_TEXT_ALIGN_CENTER, &font_18, INK, name));
        }
    }
    show_row(id);
}

static void build_settings(lv_obj_t *p) {
    for (int i = 0; i < 4; i++) {
        tab_buttons[i] = pill(p, 24 + i * 106, 14, 100, 48);
        make_button(tab_buttons[i], on_tab, LV_EVENT_CLICKED, i);
        lv_obj_center(label(tab_buttons[i], 0, 0, 96, LV_TEXT_ALIGN_CENTER, &font_18, INK2, TAB_NAMES[i]));
        tabs[i] = box(p, 0, 70, 456, 250, GROUND, 0);
        lv_obj_set_style_bg_opa(tabs[i], LV_OPA_TRANSP, 0);
        for (int r = 0; r < 3; r++) build_row(tabs[i], TAB_ROWS[i][r], 42 + r * 78);
    }
    show_tab(0);
}

// ---------- Système ----------

enum { INFO_BOND, INFO_TEMP, INFO_UPTIME, INFO_VERSION, INFO_CPU, INFO_FPS, INFO_RAM, INFO_PSRAM, INFO_COUNT };
static int slide_fps = 0, eyes_fps = 0;  // images par seconde du dernier glissement, et des yeux
static lv_obj_t *info[INFO_COUNT], *phone_dot, *phone_label;

static void on_forget(lv_event_t *) { media_forget(); }
static void on_net(lv_event_t *e) { net_restart((NetMode)(intptr_t)lv_event_get_user_data(e)); }

static void build_system(lv_obj_t *p) {
    caption(p, 18, "SYSTÈME");
    lv_obj_t *chip = pill(p, 140, 46, 200, 40);
    phone_dot = box(chip, 16, 14, 10, 10, INK3, LV_RADIUS_CIRCLE);
    phone_label = label(chip, 34, 7, 166, LV_TEXT_ALIGN_LEFT, &font_18, INK2, "");

    const char *names[INFO_COUNT] = {"Lien", "Puce", "Allumé", "Version", "Processeur", "Images/s", "RAM libre", "PSRAM libre"};
    for (int i = 0; i < INFO_COUNT; i++) {
        int x = i < 4 ? 32 : 250, y = 94 + i % 4 * 32;
        label(p, x, y, 130, LV_TEXT_ALIGN_LEFT, &font_18, INK3, names[i]);
        info[i] = label(p, x + 100, y, 94, LV_TEXT_ALIGN_RIGHT, &font_18, INK, "");
        if (i % 4 < 3) box(p, x, y + 27, 194, 1, HAIRLINE, 0);
    }
    set_text(info[INFO_VERSION], FW_VERSION);

    const struct { const char *text; lv_event_cb_t cb; lv_event_code_t code; int value; } buttons[] = {
        {"Page web", on_net, LV_EVENT_CLICKED, NET_WEB}, {"Mise à jour", on_net, LV_EVENT_CLICKED, NET_UPDATE}, {"Oublier l'iPhone\nappui long", on_forget, LV_EVENT_LONG_PRESSED, 0}};
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = pill(p, i < 2 ? 24 + i * 128 : 280, 230, i < 2 ? 120 : 168, 62);
        make_button(b, buttons[i].cb, buttons[i].code, buttons[i].value);
        lv_obj_center(label(b, 0, 0, i < 2 ? 116 : 164, LV_TEXT_ALIGN_CENTER, &font_18, INK, buttons[i].text));
    }
}

static void update_system() {
    SystemInfo s = system_info();
    char text[24];
    set_text(phone_label, media.connected ? "iPhone connecté" : "iPhone absent");
    lv_obj_set_style_bg_color(phone_dot, media.connected ? POSITIVE : INK3, 0);
    set_text(info[INFO_BOND], setting(SET_BOND) ? bond.name() : "--");
    snprintf(text, sizeof(text), "%.0f °C", s.chip_temp);
    set_text(info[INFO_TEMP], text);
    snprintf(text, sizeof(text), "%u h %02u", (unsigned)(s.uptime_s / 3600), (unsigned)(s.uptime_s / 60 % 60));
    set_text(info[INFO_UPTIME], text);
    snprintf(text, sizeof(text), "%u MHz", (unsigned)s.cpu_mhz);
    set_text(info[INFO_CPU], text);
    snprintf(text, sizeof(text), eyes_fps ? "%d / %d" : "%d", slide_fps, eyes_fps);
    set_text(info[INFO_FPS], text);
    snprintf(text, sizeof(text), "%u Ko", (unsigned)(s.free_ram / 1024));
    set_text(info[INFO_RAM], text);
    snprintf(text, sizeof(text), "%.1f Mo", s.free_psram / 1048576.0f);
    set_text(info[INFO_PSRAM], text);
}

// ---------- Heure, appels et notifications, par-dessus toutes les pages ----------

static const uint32_t TOAST_MS = 6000;
static lv_obj_t *clock_label, *toast, *toast_app, *toast_title, *toast_message, *call_screen, *call_name;
static uint32_t toast_until = 0;
static Painted backdrop;

static void on_toast(lv_event_t *) { toast_until = 0; }
static void on_answer(lv_event_t *e) {
    phone_answer(lv_event_get_user_data(e) != nullptr);
    lv_obj_add_flag(call_screen, LV_OBJ_FLAG_HIDDEN);
}

// Appui long, et en bas de l'écran : tapoter un écran noir ne doit pas confirmer une version qui n'affiche rien.
static void on_keep(lv_event_t *e) {
    version_keep();
    lv_obj_delete_async((lv_obj_t *)lv_event_get_user_data(e));
}

static void build_keep_screen() {
    lv_obj_t *screen = box(lv_layer_top(), 0, 0, 480, 320, GROUND, 0);
    lv_obj_set_style_bg_image_src(screen, &backdrop, 0);
    lv_obj_add_flag(screen, LV_OBJ_FLAG_CLICKABLE);
    caption(screen, 44, "MISE À JOUR");
    label(screen, 40, 70, 400, LV_TEXT_ALIGN_CENTER, &font_32, INK, "Version " FW_VERSION);
    label(screen, 40, 126, 400, LV_TEXT_ALIGN_CENTER, &font_18, INK2, "Un souci ? Coupe l'alimentation et rallume :\nl'ancienne version reviendra.");
    lv_obj_t *keep = accent_box(screen, 90, 226, 300, 70, 35);
    lv_obj_add_flag(keep, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_opa(keep, LV_OPA_60, LV_STATE_PRESSED);
    lv_obj_add_event_cb(keep, on_keep, LV_EVENT_LONG_PRESSED, screen);
    lv_obj_center(label(keep, 0, 0, 290, LV_TEXT_ALIGN_CENTER, &font_18, GROUND, "Garder cette version\nappui long"));
}

static void build_overlays() {
    lv_obj_t *top = lv_layer_top();
    clock_label = label(top, 24, 14, 80, LV_TEXT_ALIGN_LEFT, &font_18, INK2, "");

    toast = box(top, 16, 10, 440, 96, SURFACE1, 22);
    lv_obj_set_style_border_color(toast, HAIRLINE, 0);
    lv_obj_set_style_border_width(toast, 1, 0);
    make_button(toast, on_toast, LV_EVENT_CLICKED, 0);
    toast_app = label(toast, 20, 8, 400, LV_TEXT_ALIGN_LEFT, &font_caption, INK3, "");
    lv_obj_add_style(toast_app, &style_accent_text, 0);
    lv_obj_remove_local_style_prop(toast_app, LV_STYLE_TEXT_COLOR, 0);
    toast_title = label(toast, 20, 32, 400, LV_TEXT_ALIGN_LEFT, &font_18, INK, "");
    toast_message = label(toast, 20, 60, 400, LV_TEXT_ALIGN_LEFT, &font_18, INK2, "");
    for (lv_obj_t *l : {toast_title, toast_message}) {
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_height(l, 26);
    }
    lv_obj_add_flag(toast, LV_OBJ_FLAG_HIDDEN);

    if (version_pending()) build_keep_screen();  // sous l'écran d'appel : un appel passe devant

    call_screen = box(top, 0, 0, 480, 320, GROUND, 0);
    lv_obj_set_style_bg_image_src(call_screen, &backdrop, 0);
    lv_obj_add_flag(call_screen, LV_OBJ_FLAG_CLICKABLE);  // rien ne passe aux boutons de la page dessous
    caption(call_screen, 50, "APPEL");
    call_name = label(call_screen, 30, 80, 420, LV_TEXT_ALIGN_CENTER, &font_32, INK, "");
    lv_label_set_long_mode(call_name, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    for (int accept = 0; accept < 2; accept++) {
        lv_obj_t *b = box(call_screen, accept ? 248 : 40, 170, 192, 104, accept ? POSITIVE : NEGATIVE, 28);
        make_button(b, on_answer, LV_EVENT_CLICKED, accept);
        lv_obj_center(label(b, 0, 0, 180, LV_TEXT_ALIGN_CENTER, &font_32, GROUND, accept ? "Répondre" : "Refuser"));
    }
    lv_obj_add_flag(call_screen, LV_OBJ_FLAG_HIDDEN);
}

static void update_overlays(uint32_t now) {
    static uint32_t seen_notif = 0;
    static bool was_ringing = false;
    char text[8] = "";
    if (clock_known && setting(SET_CLOCK) && page != OPTIONS) snprintf(text, sizeof(text), "%02d:%02d", clock_time.hour, clock_time.minute);
    set_text(clock_label, text);

    bool ringing = phone.call && setting(SET_CALLS);
    if (ringing) set_text(call_name, phone.caller);
    if (ringing != was_ringing) {
        lv_obj_set_flag(call_screen, LV_OBJ_FLAG_HIDDEN, !ringing);
        if (ringing) react(MOOD_SURPRISED, 2000);
    }
    was_ringing = ringing;

    if (phone.notif_id != seen_notif) {
        static uint32_t others = 0;  // arrivées pendant que la notification est à l'écran
        others = (now < toast_until ? others + 1 : 0) + phone.notif_id - seen_notif - 1;
        seen_notif = phone.notif_id;
        if (setting(SET_NOTIFS)) {
            bool message = setting(SET_NOTIFS) == 2 && phone.message[0];
            char app[72];
            snprintf(app, sizeof(app), others > 1 ? "%s   + %u autres" : others ? "%s   + %u autre" : "%s", phone.app, (unsigned)others);
            set_text(toast_app, app);
            set_text(toast_title, phone.title);
            set_text(toast_message, message ? phone.message : "");
            lv_obj_set_height(toast, message ? 96 : 68);
            toast_until = now + TOAST_MS;
            react(MOOD_SURPRISED, 900);
        }
    }
    lv_obj_set_flag(toast, LV_OBJ_FLAG_HIDDEN, now >= toast_until);
}

// ---------- Navigation ----------

static const uint32_t SLIDE_MS = 260;
static uint32_t measured_at, measured_frames;
static bool sliding = false;

static void start_measure(uint32_t now) {
    measured_at = now;
    measured_frames = frames_shown();
}

// Pendant un glissement, puis toutes les 2 secondes sur la page des yeux.
static void measure_fps(uint32_t now) {
    uint32_t elapsed = now - measured_at;
    if (sliding ? elapsed < SLIDE_MS : elapsed < 2000) return;
    int fps = (int)((frames_shown() - measured_frames) * 1000 / elapsed);
    if (sliding) slide_fps = fps;
    else if (page == COMPANION) eyes_fps = fps;
    sliding = false;
    start_measure(now);
}

static bool page_enabled(int p) {
    switch (p) {
        case SPECTRUM: return setting(SET_PAGE_SPECTRUM);
        case DECIBELS: return setting(SET_PAGE_DECIBELS);
        case COMPANION: return setting(SET_PAGE_COMPANION);
        case LEDS: return setting(SET_LED);
        default: return true;
    }
}

static void show_dots() {
    for (int i = 0; i < PAGE_COUNT; i++) lv_obj_set_style_opa(lv_obj_get_child(dots[i], 0), i == page ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
}

static void layout_dots() {
    int count = 0, i = 0;
    for (int p = 0; p < PAGE_COUNT; p++) count += page_enabled(p);
    for (int p = 0; p < PAGE_COUNT; p++) {
        lv_obj_set_flag(dots[p], LV_OBJ_FLAG_HIDDEN, !page_enabled(p));
        if (page_enabled(p)) lv_obj_set_y(dots[p], 156 - (count - 1) * 10 + i++ * 20);
    }
}

static void on_gesture(lv_event_t *) {
    lv_indev_t *indev = lv_indev_active();
    lv_dir_t dir = lv_indev_get_gesture_dir(indev);
    if (dir != LV_DIR_TOP && dir != LV_DIR_BOTTOM) return;
    bool up = dir == LV_DIR_TOP;
    do page = (page + (up ? 1 : PAGE_COUNT - 1)) % PAGE_COUNT;
    while (!page_enabled(page));
    lv_indev_wait_release(indev);  // le bouton sous le doigt ne doit pas se déclencher
    lv_screen_load_anim(pages[page], up ? LV_SCR_LOAD_ANIM_MOVE_TOP : LV_SCR_LOAD_ANIM_MOVE_BOTTOM, SLIDE_MS, 0, false);
    start_measure(lv_tick_get());
    sliding = true;
    show_dots();
}

static void tick_fast(lv_timer_t *) {
    static uint32_t last = 0;
    uint32_t now = lv_tick_get();
    step33 = LV_MIN(3.0f, (now - last) / 33.0f);  // après un blocage, pas de saut
    last = now;
    measure_fps(now);
    update_sound(now);
    if (!sliding) build_sprite();
    if (page == SPECTRUM) update_spectrum();
    if (page == COMPANION) update_companion(now);
}

static void tick_slow(lv_timer_t *) {
    bool was_connected = media.connected;
    char old_title[sizeof(media.title)];
    strcpy(old_title, media.title);
    media = media_get();
    phone = phone_get();
    clock_known = clock_now(&clock_time);
    uint32_t now = lv_tick_get();  // après media_get(), sinon now - media.stamp peut être négatif
    if (media.connected && !was_connected) react(!setting(SET_BOND) || bond.level() > 0 ? MOOD_HAPPY : MOOD_CURIOUS, 3000);
    if (media.playing) last_event = now;
    if (old_title[0] && media.title[0] && strcmp(old_title, media.title) != 0) react(MOOD_SURPRISED, 700);
    static float usual_db = NAN;  // un bruit soudain le surprend, pas une musique forte
    if (sound_db >= DB_LOUD && sound_db > usual_db + 15) react(MOOD_SURPRISED, 800);
    usual_db = isnan(usual_db) || isnan(sound_db) ? sound_db : usual_db + (sound_db - usual_db) * 0.1f;
    update_bond(now);
    update_overlays(now);
    update_music(now);
    update_decibels(sound_db);
    if (!lv_slider_is_dragged(rows[SET_DAY].slider) && !lv_slider_is_dragged(rows[SET_NIGHT].slider)) update_brightness();
    if (page == LEDS) show_leds();
    if (page == SYSTEM) update_system();
}

static void ui_common_begin() {
    // Lu à 60 Hz, un doigt lent avance trop peu entre deux lectures et LVGL ne reconnaît plus le glissement.
    lv_timer_set_period(lv_indev_get_read_timer(lv_indev_get_next(nullptr)), 33);
    lv_style_init(&style_fill);
    lv_style_init(&style_accent_text);
    painter_begin();
    // Bandes partagées entre les deux cœurs. Mesuré : avec 2, un seul dessine les yeux ; avec 8, le découpage coûte trop.
    lv_display_set_tile_cnt(lv_display_get_default(), 4);
    painted_init(backdrop, nullptr, 0, 0, W, H);
    build_halo();
    apply_accent();
    lv_obj_set_style_bg_image_src(lv_layer_bottom(), &backdrop, 0);  // sous les pages : elles glissent, pas lui
}

static lv_obj_t *new_page() {
    lv_obj_t *p = lv_obj_create(nullptr);
    lv_obj_set_style_bg_opa(p, LV_OPA_TRANSP, 0);  // laisse voir le halo
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    return p;
}

void ui_begin() {
    ui_common_begin();
    mic_enable(setting(SET_MIC));
    led_enable(setting(SET_LED));
    bond.points = LV_CLAMP(0, pref_get("lien", 200), 1000);
    bond.last_day = pref_get("jour", 0);

    void (*const builders[PAGE_COUNT])(lv_obj_t *) = {build_music, build_spectrum, build_decibels, build_companion, build_leds, build_settings, build_system};
    for (int i = 0; i < PAGE_COUNT; i++) {
        pages[i] = new_page();
        lv_obj_add_event_cb(pages[i], on_gesture, LV_EVENT_GESTURE, nullptr);
        builders[i](pages[i]);
        dots[i] = box(lv_layer_top(), 464, 0, 8, 8, SURFACE2, LV_RADIUS_CIRCLE);
        accent_box(dots[i], 0, 0, 8, 8, LV_RADIUS_CIRCLE);
    }
    layout_dots();
    show_dots();
    build_overlays();
    update_brightness();
    update_companion(0);
    lv_screen_load(pages[page]);
    lv_timer_create(tick_fast, LV_DEF_REFR_PERIOD, nullptr);
    lv_timer_ready(lv_timer_create(tick_slow, 150, nullptr));
}

// ---------- Page web et mise à jour ----------

static lv_obj_t *net_title, *net_line, *net_detail, *net_qr, *net_bar;

static void tick_session(lv_timer_t *) {
    static char shown_qr[sizeof(NetStatus::qr)] = "";
    NetStatus s = net_status();
    bool qr = s.qr[0];
    set_text(net_title, s.title);
    set_text(net_line, s.line);
    set_text(net_detail, s.detail);
    int x = qr ? 214 : 40, w = qr ? 240 : 400;  // le texte laisse la place au QR code
    for (lv_obj_t *l : {net_title, net_line, net_detail}) {
        lv_obj_set_x(l, x);
        lv_obj_set_width(l, w);
        lv_obj_set_style_text_align(l, qr ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_set_flag(net_qr, LV_OBJ_FLAG_HIDDEN, !qr);
    if (qr && strcmp(shown_qr, s.qr) != 0) {
        strcpy(shown_qr, s.qr);
        lv_qrcode_update(net_qr, s.qr, strlen(s.qr));
    }
    lv_obj_set_flag(net_bar, LV_OBJ_FLAG_HIDDEN, s.progress < 0);
    lv_obj_set_width(net_bar, 8 + (int)(392 * LV_CLAMP(0.0f, s.progress, 1.0f)));
}

void ui_session_begin() {
    ui_common_begin();
    clock_known = clock_now(&clock_time);  // l'heure survit au redémarrage
    update_brightness();
    lv_obj_t *p = new_page();
    net_title = label(p, 40, 48, 400, LV_TEXT_ALIGN_CENTER, &font_18, INK3, "");
    net_line = label(p, 40, 76, 400, LV_TEXT_ALIGN_CENTER, &font_32, INK, "");
    lv_label_set_long_mode(net_line, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    net_detail = label(p, 40, 128, 400, LV_TEXT_ALIGN_CENTER, &font_18, INK2, "");
    net_qr = lv_qrcode_create(p);
    lv_qrcode_set_size(net_qr, 150);
    lv_qrcode_set_dark_color(net_qr, GROUND);
    lv_qrcode_set_light_color(net_qr, INK);
    lv_obj_set_pos(net_qr, 34, 52);
    lv_obj_set_style_border_color(net_qr, INK, 0);  // marge claire, nécessaire à l'appareil photo
    lv_obj_set_style_border_width(net_qr, 8, 0);
    net_bar = accent_box(p, 40, 206, 8, 10, 5);
    lv_obj_t *quit = pill(p, 150, 236, 180, 60);
    make_button(quit, on_net, LV_EVENT_CLICKED, NET_NONE);
    lv_obj_center(label(quit, 0, 0, 170, LV_TEXT_ALIGN_CENTER, &font_18, INK, "Quitter"));
    lv_screen_load(p);
    lv_timer_ready(lv_timer_create(tick_session, 100, nullptr));
}
