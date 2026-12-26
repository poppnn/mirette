// Trames Govee (protocole non officiel, d'après poppnn/m5dial-music), sans dépendance matérielle.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "settings.h"

// Blanc, rouge, orange, jaune, vert, cyan, bleu, violet, rose
static const uint32_t LED_COLORS[] = {0xFFFFFF, 0xFF0000, 0xFF5A00, 0xFFC800, 0x00FF28, 0x00DCFF, 0x003CFF, 0x9600FF, 0xFF008C};
static const int LED_FREE = 9;  // « Teinte libre »

inline uint32_t hue_color(int hue) {
    auto channel = [&](int shift) {
        float k = fmodf(shift + hue / 60.0f, 6);
        return (uint32_t)(255 * (1 - fmaxf(0, fminf(1, fminf(k, 4 - k)))));
    };
    return channel(5) << 16 | channel(3) << 8 | channel(1);
}

inline uint32_t led_color() { return setting(SET_LED_COLOR) == LED_FREE ? hue_color(setting(SET_LED_HUE)) : LED_COLORS[setting(SET_LED_COLOR)]; }

// La barre écrase le bas de sa plage : cette courbe rend chaque cran visible.
inline uint8_t led_bar_level(int percent) { return (uint8_t)lroundf(100 * powf(percent / 100.0f, 0.4f)); }

// 20 octets : 0x33, commande, données, zéros, puis le OU exclusif de tout le reste.
inline void govee_frame(uint8_t *out, const uint8_t *payload, int n) {
    memset(out, 0, 20);
    memcpy(out, payload, n);
    for (int i = 0; i < 19; i++) out[19] ^= out[i];
}
