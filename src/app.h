// Ce que l'interface attend du matériel. src/ l'implémente sur l'ESP32, sim/ sur PC.
#pragma once
#include <stdint.h>

// Taille de l'écran ; platformio.ini la change pour le CYD
#ifndef UI_WIDTH
#define UI_WIDTH 480
#define UI_HEIGHT 320
#endif

struct MediaState {
    bool connected;
    bool playing;
    float duration, elapsed, rate;  // secondes ; elapsed est vrai à l'instant stamp (ms)
    uint32_t stamp;
    float volume;  // 0..1, négatif si l'iPhone ne l'a pas encore donné
    char title[128];
    char artist[128];
};

enum MediaCommand : uint8_t { CMD_TOGGLE = 2, CMD_NEXT = 3, CMD_PREVIOUS = 4, CMD_VOLUME_UP = 5, CMD_VOLUME_DOWN = 6 };

void media_begin();
MediaState media_get();
void media_command(MediaCommand cmd);
void media_set_volume(float volume);
void media_forget();  // efface l'appairage

struct SystemInfo {
    uint32_t free_ram;
    uint32_t free_psram;
    float chip_temp;
    uint32_t uptime_s;
};

SystemInfo system_info();
void brightness_show(int percent);
int pref_get(const char *key, int fallback);  // réglages gardés à l'extinction
void pref_set(const char *key, int value);
void mic_enable(bool on);
bool mic_read(float *db, float *bands);  // AUDIO_BANDS niveaux ; false sans micro ou sans signal

void ui_begin();
int ui_page();
int ui_mood();
