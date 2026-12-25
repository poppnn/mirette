// Apple Media Service : décodage des notifications et réglage du volume, sans dépendance matérielle.
#pragma once
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"

enum : uint8_t { AMS_PLAYER = 0, AMS_TRACK = 2 };
enum : uint8_t { PLAYER_PLAYBACK = 1, PLAYER_VOLUME = 2 };
enum : uint8_t { TRACK_ARTIST = 0, TRACK_TITLE = 2, TRACK_DURATION = 3 };

// Nombre positif raisonnable, 0 sinon (« nan », texte abîmé...).
inline float ams_number(const char *text) {
    float v = strtof(text, nullptr);
    return v >= 0 && v < 1e6f ? v : 0;
}

// Trame : entité, attribut, drapeaux, puis texte UTF-8 sans zéro final.
inline void ams_apply(MediaState &s, const uint8_t *data, size_t len, uint32_t now) {
    if (len < 3) return;
    char text[128];
    size_t n = len - 3 < sizeof(text) - 1 ? len - 3 : sizeof(text) - 1;
    memcpy(text, data + 3, n);
    text[n] = 0;

    if (data[0] == AMS_TRACK && data[1] == TRACK_TITLE) strcpy(s.title, text);
    else if (data[0] == AMS_TRACK && data[1] == TRACK_ARTIST) strcpy(s.artist, text);
    else if (data[0] == AMS_PLAYER && data[1] == PLAYER_PLAYBACK) {  // « état,vitesse,position »
        s.playing = text[0] == '1';
        const char *rate = strchr(text, ','), *elapsed = rate ? strchr(rate + 1, ',') : nullptr;
        s.rate = rate ? ams_number(rate + 1) : 1;
        s.elapsed = elapsed ? ams_number(elapsed + 1) : 0;
        s.stamp = now;
    } else if (data[0] == AMS_TRACK && data[1] == TRACK_DURATION) s.duration = ams_number(text);
    else if (data[0] == AMS_PLAYER && data[1] == PLAYER_VOLUME) {
        float v = strtof(text, nullptr);
        s.volume = !n ? -1 : v >= 0 && v <= 1 ? v : s.volume;
    }
}

// L'iPhone n'accepte que « plus » et « moins », par crans de 1/16 : renvoie +1, -1, ou 0 une fois au plus près.
inline int volume_step(float current, float target) {
    const float half_step = 0.032f;
    return target - current > half_step ? 1 : current - target > half_step ? -1 : 0;
}

// Suite de crans vers une cible. S'arrête si elle est dépassée, mais repart si l'utilisateur en choisit une autre.
struct VolumeStepper {
    int last = 0;
    float target = -1;
    int next(float current, float wanted) {
        if (wanted != target) last = 0;
        target = wanted;
        int direction = wanted < 0 || current < 0 ? 0 : volume_step(current, wanted);
        return last = direction == -last ? 0 : direction;
    }
};
