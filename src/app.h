// Ce que l'interface attend du matériel. src/ l'implémente sur l'ESP32, sim/ sur PC.
#pragma once
#include <stdint.h>
#include "bond.h"
#include "settings.h"

#ifndef FW_VERSION  // fourni par la compilation GitHub
#define FW_VERSION "dev"
#endif

#define UI_WIDTH 480
#define UI_HEIGHT 320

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

struct PhoneState {
    bool call;
    char caller[64];
    uint32_t notif_id;  // change à chaque nouvelle notification
    char app[40], title[96], message[160];
};
PhoneState phone_get();
void phone_answer(bool accept);
bool clock_now(ClockTime *t);  // false tant que l'iPhone n'a pas donné l'heure

enum LedStatus { LED_OFF, LED_SEARCHING, LED_CONNECTED };
void led_enable(bool on);  // cherche la barre et reste connecté
LedStatus led_status();

// Page web de réglages et mise à jour : l'écran redémarre sans Bluetooth, dont la mémoire sert au Wi-Fi.
enum NetMode { NET_NONE, NET_WEB, NET_UPDATE };
struct NetStatus {
    char title[40], line[80], detail[120];
    char qr[80];     // vide = pas de QR code
    float progress;  // 0..1, négatif = pas de barre
};
void net_restart(NetMode mode);
NetStatus net_status();
bool version_pending();  // reçue sans fil, pas encore confirmée
void version_keep();

struct SystemInfo {
    uint32_t free_ram;
    uint32_t free_psram;
    float chip_temp;
    uint32_t uptime_s;
    uint32_t cpu_mhz;
};

SystemInfo system_info();
uint32_t frames_shown();  // images envoyées à l'écran depuis le démarrage
void brightness_show(int percent);
void mic_enable(bool on);
bool mic_read(float *db, float *bands);  // AUDIO_BANDS niveaux ; false sans micro ou sans signal

void ui_begin();
void ui_session_begin();  // écran de la page web ou de la mise à jour
int ui_page();
int ui_mood();
