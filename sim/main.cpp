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
#include "../src/dns.h"
#include "../src/eyes.h"
#include "../src/govee.h"
#include "../src/outfits.h"
#include "../src/phone_protocol.h"
#include "../src/webui.h"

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
SystemInfo system_info() { return {182 * 1024, 7600 * 1024, 47, 5025, 240}; }
static PhoneState phone = {};
static int answered = -1, net_mode = -1;
static ClockTime clock_value = {};
static LedStatus leds = LED_OFF;
static NetStatus net = {};
PhoneState phone_get() { return phone; }
void phone_answer(bool accept) {
    answered = accept;
    phone.call = false;
}
bool clock_now(ClockTime *t) {
    *t = clock_value;
    return t->year != 0;
}
void led_enable(bool on) { leds = on ? LED_CONNECTED : LED_OFF; }
LedStatus led_status() { return leds; }
void net_restart(NetMode mode) { net_mode = mode; }
NetStatus net_status() { return net; }
static bool pending = false;
bool version_pending() { return pending; }
void version_keep() { pending = false; }
static int shown = 0;
void brightness_show(int p) { shown = p; }
int pref_get(const char *k, int d) { return prefs.count(k) ? prefs[k] : d; }
void pref_set(const char *k, int v) { prefs[k] = v; }

static const char *const OUT = "sim/out/";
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
static uint32_t shown_frames = 0;
uint32_t frames_shown() { return shown_frames; }
static lv_indev_data_t finger;

// Le fond ne bouge pas quand on change de page : ces colonnes, sans contenu, restent identiques à chaque image.
static uint16_t still[UI_HEIGHT][UI_WIDTH];
static int still_column = -1;
static void check_still() {
    if (still_column < 0) return;
    for (int y = 0; y < UI_HEIGHT; y++) assert(frame[y][2] == still[y][2] && frame[y][still_column] == still[y][still_column]);
}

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

static void test_rules() {
    assert(night_hour(23, 21, 7) && night_hour(3, 21, 7) && !night_hour(7, 21, 7) && !night_hour(12, 21, 7));
    assert(night_hour(2, 0, 6) && !night_hour(6, 0, 6) && !night_hour(5, 8, 8));

    assert(day_number({2026, 1, 1}) - day_number({2025, 12, 31}) == 1 && day_number({2028, 3, 1}) - day_number({2028, 2, 28}) == 2);
    Bond b;
    b.see(1000);
    b.see(1002);
    assert(b.points == 200);
    b.see(1006);
    assert(b.points == 180);
    b.see(3000);
    assert(b.points == 0 && b.level() == 0);
    b.add(5000);
    assert(b.points == 1000 && b.level() == 3);

    assert(season_outfit({2026, 12, 26}) == OUTFIT_HAT && season_outfit({2027, 1, 6}) == OUTFIT_HAT && season_outfit({2027, 1, 7}) == OUTFIT_NONE);
    assert(season_outfit({2027, 7, 14}) == OUTFIT_GLASSES && season_outfit({2027, 10, 31}) == OUTFIT_EARS);

    const uint8_t time[] = {0xEA, 0x07, 12, 26, 22, 5, 30, 6, 0, 0};
    ClockTime t;
    int second;
    assert(cts_parse(time, sizeof(time), &t, &second) && t.year == 2026 && t.month == 12 && t.hour == 22 && second == 30);
    assert(!cts_parse(time, 6, &t, &second));
    const uint8_t bad[] = {0xEA, 0x07, 13, 26, 22, 5, 30};
    assert(!cts_parse(bad, sizeof(bad), &t, &second));

    const uint8_t attributes[] = {0, 3, 0, 'a', 'b', 'c', 1, 3, 0, 'h', '\n', 'i'};
    std::string text[4];
    assert(ancs_attributes(attributes, sizeof(attributes), 2, text) && text[0] == "abc" && text[1] == "h i");
    assert(!ancs_attributes(attributes, sizeof(attributes) - 1, 2, text));  // réponse coupée : on attend la suite

    uint8_t frame[20];
    const uint8_t on[] = {0x33, 0x01, 0x01};
    govee_frame(frame, on, 3);
    assert(frame[19] == (0x33 ^ 1 ^ 1) && frame[3] == 0);
    const uint8_t alive[] = {0xAA, 0x01};
    govee_frame(frame, alive, 2);
    assert(frame[19] == 0xAB);
    assert(hue_color(0) == 0xFF0000 && hue_color(120) == 0x00FF00 && hue_color(240) == 0x0000FF && hue_color(60) == 0xFFFF00);
    assert(led_bar_level(100) == 100 && led_bar_level(5) > 20);

    int value = 7;
    assert(config_number("3", SET_ACCENT, &value) && value == 3);
    for (const char *wrong : {"6", "-1", "", "2x", "99999999999999"}) assert(!config_number(wrong, SET_ACCENT, &value) && value == 3);
    assert(!setting_set(SET_DAY, 0) && setting(SET_DAY) == 80);
    prefs["accent"] = 42;  // mémoire abîmée : valeur par défaut
    settings_load();
    assert(setting(SET_ACCENT) == 0);
    prefs.clear();
    for (const Setting &s : SETTINGS) {  // la clé tient en mémoire (15 caractères) et chaque choix a un nom
        assert(strlen(s.key) <= 15 && s.fallback >= s.min && s.fallback <= s.max);
        int names = 1;
        for (const char *c = s.names; c && *c; c++) names += *c == '|';
        assert(!s.names || names == s.max - s.min + 1);
    }
    std::string json = config_json("L'iPhone \"de\" test");
    assert(json.find("\\\"de\\\"") != std::string::npos && json.back() == '}');
}

static void test_dns() {
    const uint8_t ip[4] = {192, 168, 4, 1};
    uint8_t out[DNS_MAX];
    // « captive.apple.com », type à la fin, puis l'option EDNS que les téléphones ajoutent
    std::string name("\x12\x34\x01\x00\x00\x01\x00\x00\x00\x00\x00\x01\x07" "captive\x05" "apple\x03" "com\x00", 31), edns("\x00\x00\x29\x10\x00\x00\x00\x00\x00\x00\x00", 11);
    auto ask = [&](const std::string &q) { return dns_reply((const uint8_t *)q.data(), q.size(), ip, out); };
    std::string ipv4 = name + std::string("\0\x01\0\x01", 4), ipv6 = name + std::string("\0\x1C\0\x01", 4), https = name + std::string("\0\x41\0\x01", 4);
    assert(ask(ipv4 + edns) == ipv4.size() + 16 && out[0] == 0x12 && out[7] == 1 && out[11] == 0 && !(out[3] & 15));
    assert(!memcmp(out + ipv4.size() + 12, ip, 4));
    assert(ask(ipv6) == ipv6.size() && out[7] == 0 && !(out[3] & 15));  // « rien de ce type », pas une erreur
    assert(ask(https + edns) == https.size() && out[7] == 0);
    for (size_t n = 0; n < ipv4.size(); n++) assert(ask(ipv4.substr(0, n)) == 0);  // coupée n'importe où
    std::string endless = name.substr(0, 12) + std::string(400, '\x3F');
    assert(ask(endless) == 0);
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
    prefs = {{"accent", accent}, {"yeux", eyes}, {"tenue", 0}};
    settings_load();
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
    settings_load();
    test_protocol();
    test_audio();
    test_dns();
    test_rules();
    settings_load();
    media = EMPTY;

    lv_init();
    lv_tick_set_cb([]() -> uint32_t { return now_ms; });
    static uint8_t buffers[2][UI_WIDTH * UI_HEIGHT * 2];  // comme sur l'écran : deux images entières
    lv_display_t *display = lv_display_create(UI_WIDTH, UI_HEIGHT);
    lv_display_set_buffers(display, buffers[0], buffers[1], sizeof(buffers[0]), LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, [](lv_display_t *d, const lv_area_t *, uint8_t *px) {
        if (lv_display_flush_is_last(d)) {
            memcpy(frame, px, sizeof(frame));
            shown_frames++;
            check_still();
        }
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

    if (argc == 2) {  // écran de la page web, écrit aussi la page pour l'ouvrir dans un navigateur
        ui_session_begin();
        net = {"Page de réglages", "Wi-Fi Mirette", "Mot de passe 48151623\nScanne pour te connecter", "WIFI:T:WPA;S:Mirette;P:48151623;;", -1};
        run(300);
        capture("7_page_web");
        net = {"Page de réglages", "Connecté", "La page s'ouvre toute seule.\nSinon, scanne ce code.", "http://192.168.4.1/", -1};
        run(300);
        capture("7_page_web_connecte");
        net = {"Téléchargement", "Version 0.2.0", "Ne coupe pas l'alimentation", "", 0.62f};
        run(300);
        capture("7_mise_a_jour");
        FILE *f = fopen((std::string(OUT) + "page.html").c_str(), "wb");
        fputs(WEBUI_PAGE, f);
        fclose(f);
        f = fopen((std::string(OUT) + "config.json").c_str(), "wb");
        fputs(config_json("iPhone de test").c_str(), f);
        fclose(f);
        return 0;
    }
    if (argc == 4) {
        film(atoi(argv[2]), atoi(argv[3]));
        return 0;
    }
    pending = true;
    ui_begin();
    run(300);
    capture("0_garder");
    for (int y = 40; y < 320; y += 40) drag(240, y, 240, y);  // tapoter partout ne confirme rien
    drag(240, 280, 240, 100);
    assert(pending && ui_page() == 0);
    finger.point = {240, 260};
    finger.state = LV_INDEV_STATE_PRESSED;
    run(700);
    finger.state = LV_INDEV_STATE_RELEASED;
    run(300);
    assert(!pending);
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
    auto next = [](int column = -1) {
        int before = ui_page();
        memcpy(still, frame, sizeof(still));
        still_column = column;
        drag(240, 280, 240, 100);
        still_column = -1;
        assert(ui_page() == before + 1 || (before == 3 && ui_page() == 5));
        run(1200);
    };
    next();
    capture("2_spectre");
    next(59);  // entre deux barres du spectre
    capture("3_decibels");
    mic_wanted = true;
    db = 72;
    run(600);
    capture("3_decibels_72");
    db = NAN;
    mic_wanted = false;

    next(21);  // au bord de l'image des yeux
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
    assert(ui_page() == 5);
    capture("5_reglages");
    tap(222, 112);
    assert(prefs["accent"] == 1);
    tap(295, 190);
    assert(prefs["yeux"] == 1);
    tap(410, 268);
    assert(prefs["tenue"] == 2);
    tap(180, 268);
    tap(180, 268);
    tap(180, 268);
    assert(prefs["tenue"] == 6);  // la liste boucle
    capture("5_reglages_ocean");
    tap(180, 38);
    assert(shown == 80);
    drag(320, 112, 250, 112);
    assert(prefs["lum"] < 60 && shown == prefs["lum"] && ui_page() == 5);
    clock_value = {2026, 12, 26, 22, 5};
    run(300);
    assert(shown == 25);  // nuit automatique
    tap(200, 190);
    assert(shown == prefs["lum"] && prefs["nuit"] == 0);
    tap(300, 190);
    run(300);
    assert(shown == 25);
    capture("5_reglages_ecran");
    tap(290, 38);
    capture("5_reglages_iphone");
    tap(395, 38);
    tap(370, 112);
    assert(prefs["micro"] == 1 && mic_wanted);
    tap(220, 112);
    assert(prefs["micro"] == 0 && !mic_wanted);
    tap(370, 268);
    assert(prefs["led"] == 1 && leds == LED_CONNECTED);
    capture("5_reglages_options");

    // La page LED existe maintenant, juste avant les réglages.
    drag(240, 100, 240, 280);
    assert(ui_page() == 4 && leds == LED_CONNECTED);
    tap(184, 143);
    assert(prefs["ledcoul"] == 3);
    drag(200, 207, 300, 207);
    assert(prefs["ledcoul"] == LED_FREE && prefs["ledteinte"] > 150 && prefs["ledteinte"] < 280);
    int hue = prefs["ledteinte"];
    capture("8_led");
    drag(200, 207, 200, 60);  // glisser depuis le curseur : la page change, la couleur reste
    assert(ui_page() == 5 && leds == LED_CONNECTED && setting(SET_LED_HUE) == hue);
    drag(240, 100, 240, 280);
    tap(370, 74);
    assert(prefs["ledon"] == 0);
    next();
    tap(395, 38);
    tap(220, 268);
    assert(prefs["led"] == 0 && leds == LED_OFF);

    next();
    assert(ui_page() == 6);
    capture("6_systeme");
    tap(80, 260);
    assert(net_mode == NET_WEB);
    tap(210, 260);
    assert(net_mode == NET_UPDATE);
    tap(360, 260);
    assert(forgotten == 0);
    finger.point = {360, 260};
    finger.state = LV_INDEV_STATE_PRESSED;
    run(700);
    finger.state = LV_INDEV_STATE_RELEASED;
    run(100);
    assert(forgotten == 1);

    drag(240, 150, 240, 20);
    run(600);
    assert(ui_page() == 0 && last_command == -1 && media.volume == volume);
    capture("1_heure");
    notify(AMS_PLAYER, PLAYER_PLAYBACK, "1,1,71");
    phone = {false, "", 1, "Messages", "Camille", "On mange où ce soir ?"};
    run(300);
    capture("9_notification");
    phone.notif_id = 2;
    run(300);
    phone.notif_id = 4;  // deux arrivées entre deux lectures
    run(300);
    capture("9_notification_autres");
    run(6500);
    prefs["notifs"] = 2;
    settings_load();
    phone.notif_id = 5;
    run(300);
    capture("9_notification_texte");
    tap(240, 40);  // un toucher la ferme
    capture("1_apres_notification");
    phone.call = true;
    strcpy(phone.caller, "Camille Dupont");
    run(300);
    capture("9_appel");
    last_command = -1;
    tap(340, 220);
    assert(answered == 1 && last_command == -1);
    run(300);
    prefs["appels"] = 0;
    settings_load();
    phone.call = true;
    answered = -1;
    run(300);
    tap(240, 186);
    assert(answered == -1 && last_command == CMD_TOGGLE);  // appels coupés : l'écran n'est pas recouvert
    phone.call = false;

    // Le lien grandit avec la musique et se garde.
    int before = prefs.count("lien") ? prefs["lien"] : 200;
    run(6 * 60000);
    assert(prefs["lien"] > before && prefs["jour"] == day_number(clock_value));

    // Les pages masquées sont sautées.
    prefs["pgspectre"] = prefs["pgdb"] = 0;
    prefs["micro"] = 0;
    settings_load();
    drag(240, 150, 240, 20);
    assert(ui_page() == 3);
    const char *outfits[] = {"aucune", "saison", "lunettes", "bonnet", "oreilles", "noeud", "casque"};
    for (int i = 1; i <= 6; i++) {
        prefs["tenue"] = i;
        prefs["yeux"] = i % 3;
        settings_load();
        run(1500);
        capture((std::string("t_") + outfits[i]).c_str());
    }

    puts("OK");
    return 0;
}
