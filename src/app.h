// Ce que l'interface attend du matériel. src/ l'implémente sur l'ESP32, sim/ sur PC.
#pragma once
#include <stdint.h>

struct MediaState {
    bool connected;
    bool playing;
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
    float battery_volts;
    uint32_t uptime_s;
};

SystemInfo system_info();
int brightness_get();              // 5..100 %
void brightness_show(int percent);  // applique sans enregistrer
void brightness_save(int percent);
float mic_db();                     // NAN tant qu'aucun micro n'est branché

void ui_begin();
int ui_page();
