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

#ifndef FW_VERSION  // fourni par la compilation GitHub
#define FW_VERSION "dev"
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

// Tout est dessiné en 480x320 puis réduit. En 320x240, le contenu fait 320x213, centré en hauteur.
static const int W = UI_WIDTH, H = UI_HEIGHT;
static const float SCALE = W / 480.0f;
static int S(int v) { return (int)lroundf(v * SCALE); }
static const int TOP = (H - W * 2 / 3) / 2;

enum Page { MUSIC, SPECTRUM, DECIBELS, COMPANION, SETTINGS, SYSTEM, PAGE_COUNT };
static lv_obj_t *pages[PAGE_COUNT], *dots[PAGE_COUNT];
static int page = MUSIC;
static MediaState media;

static int accent, eye_style, mic_on, brightness;
static lv_color_t accent_a, accent_b;
static lv_style_t style_fill, style_accent_text;                 // suivent l'accent choisi

int ui_page() { return page; }

// ---------- Accent ----------

static uint16_t pack(lv_color_t c) { return lv_color_to_u16(c); }
static lv_color_t accent_at(float t) { return lv_color_mix(accent_b, accent_a, (uint8_t)(LV_CLAMP(0.0f, t, 1.0f) * 255)); }

static uint16_t blend(uint16_t under, uint16_t over, float a) {
    int t = (int)(a * 32);
    uint32_t u = (under | (uint32_t)under << 16) & 0x07E0F81F, o = (over | (uint32_t)over << 16) & 0x07E0F81F;
    uint32_t m = (u + ((o - u) * t >> 5)) & 0x07E0F81F;
    return m | m >> 16;
}

// Halo de l'accent venu du haut. Le CYD n'a pas la mémoire d'une image entière : on garde l'intensité (moitié
// gauche, un point sur deux) et la couleur de chaque niveau, tramée 4x4 car le RGB565 ferait des bandes.
static uint8_t halo[H / 2][W / 4];
static uint16_t halo_colors[64][16];

static void build_halo() {
    for (int y = 0; y < H / 2; y++)
        for (int x = 0; x < W / 4; x++) {
            float dx = (2 * x + 1 - W / 2) / SCALE * 0.5f, dy = (2 * y + 1) / SCALE + 40;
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
    int x, y;  // position dans la page, pour le halo dessous
    void (*paint)(const Painted &image, int y, int x1, int x2, uint16_t *out);  // par-dessus le halo
};

static void painted_init(Painted &image, int x, int y, int w, int h) {
    image.dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    image.dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    image.dsc.header.w = w;
    image.dsc.header.h = h;
    image.dsc.header.stride = w * 2;
    image.dsc.data = (const uint8_t *)&image;  // se désigne elle-même : c'est ainsi qu'on la reconnaît
    image.x = x;
    image.y = y;
}

static lv_result_t painter_info(lv_image_decoder_t *, lv_image_decoder_dsc_t *d, lv_image_header_t *header) {
    if (d->src_type != LV_IMAGE_SRC_VARIABLE) return LV_RESULT_INVALID;
    const lv_image_dsc_t *image = (const lv_image_dsc_t *)d->src;
    if (image->data != (const uint8_t *)image) return LV_RESULT_INVALID;
    *header = image->header;
    return LV_RESULT_OK;
}

static lv_result_t painter_open(lv_image_decoder_t *, lv_image_decoder_dsc_t *) { return LV_RESULT_OK; }

static lv_result_t painter_line(lv_image_decoder_t *, lv_image_decoder_dsc_t *d, const lv_area_t *full, lv_area_t *done) {
    static uint16_t line[W];
    static lv_draw_buf_t buffer;
    int y = done->y1 == LV_COORD_MIN ? full->y1 : done->y1 + 1;
    if (y > full->y2) return LV_RESULT_INVALID;
    *done = {full->x1, y, full->x2, y};

    const Painted &image = *(const Painted *)d->src;
    int w = lv_area_get_width(full), page_y = image.y + y;
    const uint8_t *levels_row = halo[page_y / 2];
    for (int i = 0; i < w; i++) {
        int x = image.x + full->x1 + i, near = x < W / 2 ? x : W - 1 - x;
        line[i] = halo_colors[levels_row[near / 2]][(page_y & 3) * 4 + (x & 3)];
    }
    if (image.paint) image.paint(image, y, full->x1, full->x2, line);
    lv_draw_buf_init(&buffer, w, 1, LV_COLOR_FORMAT_RGB565, w * 2, line, sizeof(line));
    d->decoded = &buffer;
    return LV_RESULT_OK;
}

static void painter_begin() {
    lv_image_decoder_t *painter = lv_image_decoder_create();
    lv_image_decoder_set_info_cb(painter, painter_info);
    lv_image_decoder_set_open_cb(painter, painter_open);
    lv_image_decoder_set_get_area_cb(painter, painter_line);
}

static void apply_accent() {
    accent_a = lv_color_hex(ACCENTS[accent][0]);
    accent_b = lv_color_hex(ACCENTS[accent][1]);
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
    lv_obj_set_pos(o, S(x), S(y));
    lv_obj_set_size(o, S(w), LV_MAX(1, S(h)));
    lv_obj_set_style_bg_color(o, color, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, S(radius), 0);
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
    lv_obj_set_pos(l, S(x), S(y));
    lv_obj_set_width(l, S(w));
    lv_obj_set_style_text_align(l, align, 0);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, text);
    return l;
}

static lv_obj_t *caption(lv_obj_t *parent, int y, const char *text) {
    lv_obj_t *l = label(parent, 40, y, 400, LV_TEXT_ALIGN_CENTER, &font_caption, INK3, text);
    lv_obj_set_style_text_letter_space(l, S(2), 0);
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
    lv_obj_set_pos(s, S(x), S(y));
    lv_obj_set_size(s, S(w), S(10));
    lv_obj_set_ext_click_area(s, S(22));
    lv_slider_set_range(s, min, max);
    lv_obj_set_style_bg_color(s, SURFACE2, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, INK, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, INK, LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, S(8), LV_PART_KNOB);
    return s;
}

// Anneau de valeur du M5Dial : piste sombre, valeur en dégradé d'accent, bouts ronds.
struct Ring {
    Painted image;  // en premier : paint_ring retrouve l'anneau à partir de l'image
    lv_obj_t *obj;
    float radius, width, start, sweep, value;  // pixels et degrés, value 0..1
};

static void paint_ring(const Painted &image, int y, int x1, int x2, uint16_t *out) {
    const Ring &r = *(const Ring *)&image;
    float size = image.dsc.header.w, dy = y + 0.5f - size / 2;
    float inner = r.radius - r.width / 2 - 1, outer = r.radius + r.width / 2 + 1;
    uint16_t track = pack(SURFACE2), color = pack(accent_at(y / size));
    auto cap = [&](float t, float dx) {  // bout rond à la fraction t
        float a = (r.start + t * r.sweep) * (float)M_PI / 180, cx = dx - r.radius * cosf(a), cy = dy - r.radius * sinf(a);
        return eye_edge(sqrtf(cx * cx + cy * cy) - r.width / 2);
    };
    for (int x = x1; x <= x2; x++) {
        float dx = x + 0.5f - size / 2, d2 = dx * dx + dy * dy;
        if (d2 < inner * inner || d2 > outer * outer) continue;
        float turn = atan2f(dy, dx) * 180 / (float)M_PI - r.start;
        while (turn < 0) turn += 360;
        float t = turn / r.sweep, body = eye_edge(fabsf(sqrtf(d2) - r.radius) - r.width / 2);
        float under = t <= 1 ? body : LV_MAX(cap(0, dx), cap(1, dx));
        uint16_t *p = out + x - x1;
        if (under > 0) *p = blend(*p, track, under);
        if (r.value <= 0) continue;
        float over = t <= r.value ? body : LV_MAX(cap(0, dx), cap(r.value, dx));
        if (over > 0) *p = blend(*p, color, over);
    }
}

static void ring_begin(Ring &r, lv_obj_t *parent, int cx, int cy, int size, int width, float start, float sweep) {
    int x = S(cx - size / 2), y = S(cy - size / 2);
    painted_init(r.image, x, y + TOP, S(size), S(size));
    r.image.paint = paint_ring;
    r.width = width * SCALE;
    r.radius = S(size) / 2.0f - r.width / 2 - 1;
    r.start = start;
    r.sweep = sweep;
    r.obj = lv_image_create(parent);
    lv_image_set_src(r.obj, &r.image);
    lv_obj_set_pos(r.obj, x, y);
}

static void ring_set(Ring &r, float value) {
    value = LV_CLAMP(0.0f, value, 1.0f);
    if (fabsf(value - r.value) < 0.002f) return;  // moins d'un pixel
    r.value = value;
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
    lv_obj_set_height(artist_label, S(26));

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
    pulse = LV_MAX(pulse * 0.82f, LV_CLAMP(0.0f, (bass - bass_average) * 2.4f, 1.0f));
    bass_average += (bass - bass_average) * 0.06f;
    for (int i = 0; i < AUDIO_BANDS; i++) levels[i] += (raw[i] - levels[i]) * (raw[i] > levels[i] ? 0.6f : 0.2f);
}

// ---------- Spectre ----------

static const int BAR_W = 12, BAR_STEP = 20, BAR_MAX = 208, BAR_BASE = 268;
static lv_obj_t *bars[AUDIO_BANDS], *peaks[AUDIO_BANDS], *spectrum_note;
static float peak_levels[AUDIO_BANDS];

static void build_spectrum(lv_obj_t *p) {
    caption(p, 18, "SPECTRE");
    for (int i = 0; i < AUDIO_BANDS; i++) {
        int x = 44 + i * BAR_STEP;
        bars[i] = accent_box(p, x, BAR_BASE - BAR_W, BAR_W, BAR_W, BAR_W / 2);
        peaks[i] = box(p, x + 3, BAR_BASE - BAR_W - 12, 6, 6, INK, LV_RADIUS_CIRCLE);
    }
    spectrum_note = label(p, 40, 282, 400, LV_TEXT_ALIGN_CENTER, &font_18, INK3, "");
}

static void update_spectrum() {
    set_text(spectrum_note, hearing ? "En direct du micro" : "Animation simulée, sans micro");
    for (int i = 0; i < AUDIO_BANDS; i++) {
        peak_levels[i] = LV_MAX(levels[i], peak_levels[i] - 0.012f);
        int h = BAR_W + (int)(levels[i] * (BAR_MAX - BAR_W));
        lv_obj_set_height(bars[i], S(BAR_BASE) - S(BAR_BASE - h));
        lv_obj_set_y(bars[i], S(BAR_BASE - h));
        lv_obj_set_y(peaks[i], S(BAR_BASE - BAR_W - 12 - (int)(peak_levels[i] * (BAR_MAX - BAR_W))));
    }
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
}

static void paint_eyes(const Painted &, int y, int x1, int x2, uint16_t *out) {
    uint16_t glint_color = pack(INK);
    for (const Eye &e : eyes) {
        float dy = y - e.cy;
        if (fabsf(dy) > e.h / 2 + 1) continue;
        uint16_t color = pack(accent_at(dy / e.h + 0.5f));
        for (int x = LV_MAX(x1, (int)(e.cx - e.w / 2 - 1)); x <= LV_MIN(x2, (int)(e.cx + e.w / 2 + 1)); x++) {
            float glint, cover = eye_cover(e, x, y, &glint);
            uint16_t *p = out + x - x1;
            if (cover > 0) *p = blend(*p, color, cover);
            if (glint > 0) *p = blend(*p, glint_color, glint);
        }
    }
}

static void build_companion(lv_obj_t *p) {
    painted_init(eyes_image, S(EYES_X), S(EYES_Y) + TOP, S(EYES_W), S(EYES_H));
    eyes_image.paint = paint_eyes;
    eyes_obj = lv_image_create(p);
    lv_image_set_src(eyes_obj, &eyes_image);
    lv_obj_set_pos(eyes_obj, S(EYES_X), S(EYES_Y));
    lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(p, on_pet, LV_EVENT_SHORT_CLICKED, nullptr);
}

static void choose_mood(uint32_t now) {
    if (now < reaction_until) mood = reaction;
    else if (media.playing) mood = MOOD_DANCE;
    else if (now - last_event > NAP_AFTER_MS) mood = MOOD_SLEEPY;
    else mood = MOOD_NEUTRAL;
    if (mood == MOOD_NEUTRAL && now > next_whim) {
        next_whim = now + lv_rand(7000, 14000);
        reaction = MOOD_CURIOUS;  // sans react() : une lubie ne le tient pas éveillé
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
    look_x += ((still ? 0 : goal_x) - look_x) * 0.25f;
    look_y += ((still ? 0 : goal_y) - look_y) * 0.25f;

    const float *to = &FACES[mood].width;
    float *from = &face.width;
    for (unsigned i = 0; i < sizeof(Face) / sizeof(float); i++) from[i] += (to[i] - from[i]) * 0.28f;

    bool blinking = now > next_blink && mood != MOOD_HAPPY && mood != MOOD_SLEEPY;
    if (now > next_blink + 130) next_blink = now + lv_rand(1800, 5000);
    openness += ((blinking ? 0.05f : 1.0f) - openness) * 0.55f;

    EyeEffect wished = mood == MOOD_DANCE && eye_style == EYES_PUPIL ? FX_RIPPLE : EFFECTS[mood];
    if (wished != effect) effect_amount -= 0.2f;  // l'ancien effet s'efface avant le nouveau
    if (effect_amount <= 0) effect = wished;
    if (wished == effect) effect_amount = LV_MIN(1.0f, effect_amount + 0.2f);

    float energy = 0;
    for (float level : levels) energy += level / AUDIO_BANDS;
    bool dancing = mood == MOOD_DANCE;
    float beat = now / 1000.0f * 2 * (float)M_PI;
    float sway = dancing ? sinf(beat * 0.5f) * LV_MIN(1.0f, 0.3f + energy) : 0, bump = dancing ? pulse : 0;
    float breath = mood == MOOD_SLEEPY ? 5 * sinf(beat * 0.25f) : 0;
    const EyeShape &shape = EYE_SHAPES[eye_style];
    for (int i = 0; i < 2; i++) {
        Eye &e = eyes[i];
        float side = i ? 1 : -1, scale = 1 + side * face.uneven;
        e.side = (int)side;
        e.w = shape.w * face.width * scale * (1 + 0.06f * bump);
        e.h = LV_MAX(8.0f, shape.h * face.height * scale * openness * (1 + 0.16f * bump));
        e.r = shape.r * scale * LV_MAX(face.width, face.height);
        e.cx = EYES_W / 2 + side * 84 + look_x + sway * 12;
        e.cy = EYES_H / 2 + look_y - side * sway * 9 + breath - 10 * bump;
        e.lid = face.lid;
        e.tilt = face.tilt;
        e.cheek = face.cheek;
        e.pupil_r = eye_style == EYES_PUPIL && effect != FX_HEART && effect != FX_SPIRAL ? 30 * scale * (1 + 0.5f * bump) : 0;
        e.pupil_x = look_x * 0.42f;
        e.pupil_y = look_y * 0.7f + face.lid * 26 - face.cheek * 26;
        e.effect = effect;
        e.amount = LV_CLAMP(0.0f, effect_amount, 1.0f);
        e.time = now % 600000 / 1000.0f;
        for (int b = 0; b < EYE_BARS; b++) {  // les graves au milieu du visage, les aigus vers l'extérieur
            const float *group = levels + (i ? b : EYE_BARS - 1 - b) * (AUDIO_BANDS / EYE_BARS);
            e.bars[b] = LV_MIN(0.96f, 0.12f + 1.2f * (group[0] + group[1] + group[2] + group[3]) / 4);
        }
        for (float *v : {&e.cx, &e.cy, &e.w, &e.h, &e.r, &e.pupil_x, &e.pupil_y, &e.pupil_r}) *v *= SCALE;
    }
    lv_obj_invalidate(eyes_obj);
}

// ---------- Réglages ----------

static const int OPT_X = 150;
static lv_obj_t *accent_marks[ACCENT_COUNT], *eye_buttons[EYE_STYLES], *mic_buttons[2], *brightness_slider, *brightness_label;

static void show_choice(lv_obj_t *const *buttons, int count, int chosen) {
    for (int i = 0; i < count; i++) {
        lv_obj_set_style_border_color(buttons[i], i == chosen ? INK : HAIRLINE, 0);
        lv_obj_set_style_border_width(buttons[i], i == chosen ? S(3) : 1, 0);
    }
}

static void show_choices() {
    for (int i = 0; i < ACCENT_COUNT; i++) lv_obj_set_style_border_opa(accent_marks[i], i == accent ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    show_choice(eye_buttons, EYE_STYLES, eye_style);
    show_choice(mic_buttons, 2, mic_on);
}

static void on_accent(lv_event_t *e) {
    accent = (int)(intptr_t)lv_event_get_user_data(e);
    pref_set("accent", accent);
    apply_accent();
    show_choices();
}

static void on_eyes(lv_event_t *e) {
    eye_style = (int)(intptr_t)lv_event_get_user_data(e);
    pref_set("yeux", eye_style);
    show_choices();
}

static void on_mic(lv_event_t *e) {
    mic_on = (int)(intptr_t)lv_event_get_user_data(e);
    pref_set("micro", mic_on);
    mic_enable(mic_on);
    show_choices();
}

static void show_brightness(int percent) {
    lv_label_set_text_fmt(brightness_label, "%d %%", percent);
    brightness_show(percent);
}

static void on_brightness(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    int value = lv_slider_get_value(brightness_slider);
    if (code == LV_EVENT_VALUE_CHANGED) show_brightness(value);
    if (code == LV_EVENT_RELEASED) {
        brightness = value;
        pref_set("lum", value);
    }
    if (code == LV_EVENT_PRESS_LOST) {  // c'était un changement de page
        lv_slider_set_value(brightness_slider, brightness, LV_ANIM_OFF);
        show_brightness(brightness);
    }
}

static void build_settings(lv_obj_t *p) {
    const char *names[] = {"Couleur", "Yeux", "Luminosité", "Micro"};
    for (int i = 0; i < 4; i++) label(p, 24, 34 + i * 74, 120, LV_TEXT_ALIGN_LEFT, &font_18, INK2, names[i]);

    for (int i = 0; i < ACCENT_COUNT; i++) {
        lv_obj_t *mark = accent_marks[i] = box(p, OPT_X + i * 49, 23, 46, 46, GROUND, LV_RADIUS_CIRCLE);
        lv_obj_set_style_bg_opa(mark, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_color(mark, INK, 0);
        lv_obj_set_style_border_width(mark, S(3), 0);
        make_button(mark, on_accent, LV_EVENT_CLICKED, i);
        lv_obj_t *disc = box(mark, 0, 0, 34, 34, lv_color_hex(ACCENTS[i][0]), LV_RADIUS_CIRCLE);
        lv_obj_set_style_bg_grad_color(disc, lv_color_hex(ACCENTS[i][1]), 0);
        lv_obj_set_style_bg_grad_dir(disc, LV_GRAD_DIR_VER, 0);
        lv_obj_center(disc);
    }

    for (int i = 0; i < EYE_STYLES; i++) {
        lv_obj_t *b = eye_buttons[i] = pill(p, OPT_X + i * 98, 92, 92, 56);
        make_button(b, on_eyes, LV_EVENT_CLICKED, i);
        const EyeShape &s = EYE_SHAPES[i];
        for (int side = -1; side <= 1; side += 2) {
            lv_obj_t *eye = accent_box(b, 0, 0, (int)(s.w / 5.4f), (int)(s.h / 5.4f), (int)(s.r / 5.4f));
            lv_obj_align(eye, LV_ALIGN_CENTER, S(side * 16), 0);
            if (i == EYES_PUPIL) lv_obj_center(box(eye, 0, 0, 11, 11, GROUND, LV_RADIUS_CIRCLE));
        }
    }

    brightness_slider = slider(p, OPT_X + 8, 190, 206, 5, 100);
    brightness_label = label(p, 380, 182, 62, LV_TEXT_ALIGN_RIGHT, &font_18, INK, "");
    lv_slider_set_value(brightness_slider, brightness, LV_ANIM_OFF);
    show_brightness(brightness);
    lv_obj_add_event_cb(brightness_slider, on_brightness, LV_EVENT_ALL, nullptr);

    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = mic_buttons[i] = pill(p, OPT_X + i * 98, 240, 92, 56);
        make_button(b, on_mic, LV_EVENT_CLICKED, i);
        lv_obj_center(label(b, 0, 0, 80, LV_TEXT_ALIGN_CENTER, &font_18, INK, i ? "Avec" : "Sans"));
    }
    show_choices();
}

// ---------- Système ----------

enum { INFO_TEMP, INFO_UPTIME, INFO_VERSION, INFO_RAM, INFO_PSRAM, INFO_COUNT };
static lv_obj_t *info[INFO_COUNT], *phone_dot, *phone_label;

static void on_forget(lv_event_t *) { media_forget(); }

static void build_system(lv_obj_t *p) {
    caption(p, 18, "SYSTÈME");
    lv_obj_t *chip = pill(p, 140, 46, 200, 40);
    phone_dot = box(chip, 16, 14, 10, 10, INK3, LV_RADIUS_CIRCLE);
    phone_label = label(chip, 34, 7, 166, LV_TEXT_ALIGN_LEFT, &font_18, INK2, "");

    const char *names[INFO_COUNT] = {"Puce", "Allumé", "Version", "RAM libre", "PSRAM libre"};
    for (int i = 0; i < INFO_COUNT; i++) {
        int x = i < 3 ? 32 : 250, y = 104 + i % 3 * 40;
        label(p, x, y, 130, LV_TEXT_ALIGN_LEFT, &font_18, INK3, names[i]);
        info[i] = label(p, x + 100, y, 94, LV_TEXT_ALIGN_RIGHT, &font_18, INK, "");
        if (i % 3 < 2 && i < INFO_COUNT - 1) box(p, x, y + 31, 194, 1, HAIRLINE, 0);
    }
    set_text(info[INFO_VERSION], FW_VERSION);

    lv_obj_t *forget = pill(p, 90, 240, 300, 56);
    make_button(forget, on_forget, LV_EVENT_LONG_PRESSED, 0);
    lv_obj_center(label(forget, 0, 0, 290, LV_TEXT_ALIGN_CENTER, &font_18, INK, "Oublier l'iPhone (appui long)"));
}

static void update_system() {
    SystemInfo s = system_info();
    char text[24];
    set_text(phone_label, media.connected ? "iPhone connecté" : "iPhone absent");
    lv_obj_set_style_bg_color(phone_dot, media.connected ? POSITIVE : INK3, 0);
    snprintf(text, sizeof(text), isnan(s.chip_temp) ? "--" : "%.0f °C", s.chip_temp);
    set_text(info[INFO_TEMP], text);
    snprintf(text, sizeof(text), "%u h %02u", (unsigned)(s.uptime_s / 3600), (unsigned)(s.uptime_s / 60 % 60));
    set_text(info[INFO_UPTIME], text);
    snprintf(text, sizeof(text), "%u Ko", (unsigned)(s.free_ram / 1024));
    set_text(info[INFO_RAM], text);
    snprintf(text, sizeof(text), s.free_psram ? "%.1f Mo" : "--", s.free_psram / 1048576.0f);
    set_text(info[INFO_PSRAM], text);
}

// ---------- Navigation ----------

static void show_dots() {
    for (int i = 0; i < PAGE_COUNT; i++) lv_obj_set_style_bg_opa(dots[i], i == page ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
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
    update_sound(now);
    if (page == SPECTRUM) update_spectrum();
    if (page == COMPANION) update_companion(now);
}

static void tick_slow(lv_timer_t *) {
    bool was_connected = media.connected;
    char old_title[sizeof(media.title)];
    strcpy(old_title, media.title);
    media = media_get();
    uint32_t now = lv_tick_get();  // après media_get(), sinon now - media.stamp peut être négatif
    if (media.connected && !was_connected) react(MOOD_HAPPY, 3000);
    if (media.playing) last_event = now;
    if (old_title[0] && media.title[0] && strcmp(old_title, media.title) != 0) react(MOOD_SURPRISED, 700);
    static float usual_db = NAN;  // un bruit soudain le surprend, pas une musique forte
    if (sound_db >= DB_LOUD && sound_db > usual_db + 15) react(MOOD_SURPRISED, 800);
    usual_db = isnan(usual_db) || isnan(sound_db) ? sound_db : usual_db + (sound_db - usual_db) * 0.1f;
    update_music(now);
    update_decibels(sound_db);
    if (page == SYSTEM) update_system();
}

void ui_begin() {
    accent = LV_CLAMP(0, pref_get("accent", 0), ACCENT_COUNT - 1);
    eye_style = LV_CLAMP(0, pref_get("yeux", EYES_CAPSULE), EYE_STYLES - 1);
    mic_on = pref_get("micro", 0) != 0;
    mic_enable(mic_on);
    brightness = LV_CLAMP(5, pref_get("lum", 80), 100);
    lv_style_init(&style_fill);
    lv_style_init(&style_accent_text);
    painter_begin();
    static Painted backdrop;
    painted_init(backdrop, 0, 0, W, H);
    build_halo();
    apply_accent();

    void (*const builders[PAGE_COUNT])(lv_obj_t *) = {build_music, build_spectrum, build_decibels, build_companion, build_settings, build_system};
    for (int i = 0; i < PAGE_COUNT; i++) {
        pages[i] = lv_obj_create(nullptr);
        lv_obj_set_style_bg_color(pages[i], GROUND, 0);
        lv_obj_set_style_bg_image_src(pages[i], &backdrop, 0);
        lv_obj_set_style_pad_top(pages[i], TOP, 0);
        lv_obj_remove_flag(pages[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(pages[i], on_gesture, LV_EVENT_GESTURE, nullptr);
        builders[i](pages[i]);
        box(lv_layer_top(), 464, 106 + i * 20, 8, 8, SURFACE2, LV_RADIUS_CIRCLE);
        dots[i] = accent_box(lv_layer_top(), 464, 106 + i * 20, 8, 8, LV_RADIUS_CIRCLE);
    }
    lv_obj_set_style_pad_top(lv_layer_top(), TOP, 0);
    show_dots();
    update_companion(0);
    lv_screen_load(pages[page]);
    lv_timer_create(tick_fast, 33, nullptr);
    lv_timer_ready(lv_timer_create(tick_slow, 150, nullptr));
}
