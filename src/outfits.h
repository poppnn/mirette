// Tenues de Mirette, dessinées pixel par pixel comme les yeux. Repère : centre du visage, en unités 480x320, y vers le bas.
#pragma once
#include <math.h>
#include <stdint.h>
#include "bond.h"
#include "eyes.h"

enum Outfit { OUTFIT_NONE, OUTFIT_SEASON, OUTFIT_GLASSES, OUTFIT_HAT, OUTFIT_EARS, OUTFIT_BOW, OUTFIT_HEADPHONES };
static const int OUTFIT_DROP[] = {0, 0, 0, 36, 20, -16, 8};  // le visage se décale pour lui faire de la place
static const uint32_t OUTFIT_ACCENT = 0xFF000000;            // couleur « accent », choisie par l'appelant

// Bonnet autour de Noël, lunettes l'été, oreilles à Halloween, casque le jour de la musique, nœud à la Saint-Valentin.
inline int season_outfit(const ClockTime &t) {
    int d = t.month * 100 + t.day;
    if (d >= 1201 || d <= 106) return OUTFIT_HAT;
    if (d == 621) return OUTFIT_HEADPHONES;
    if (d > 621 && d <= 831) return OUTFIT_GLASSES;
    if (d >= 1025 && d <= 1031) return OUTFIT_EARS;
    if (d == 214) return OUTFIT_BOW;
    return OUTFIT_NONE;
}

inline float box_distance(float x, float y, float hw, float hh, float r) {
    float qx = fabsf(x) - hw + r, qy = fabsf(y) - hh + r, mx = fmaxf(qx, 0), my = fmaxf(qy, 0);
    return sqrtf(mx * mx + my * my) + fminf(fmaxf(qx, qy), 0) - r;
}

// Distance signée (approchée) à un triangle dont les sommets tournent dans le sens horaire à l'écran.
inline float triangle_distance(float x, float y, float ax, float ay, float bx, float by, float cx, float cy) {
    auto side = [&](float px, float py, float qx, float qy) {
        float ex = qx - px, ey = qy - py;
        return ((x - px) * ey - (y - py) * ex) / sqrtf(ex * ex + ey * ey);
    };
    return fmaxf(side(ax, ay, bx, by), fmaxf(side(bx, by, cx, cy), side(cx, cy, ax, ay)));
}

// Opacité de la tenue en ce point, et sa couleur. scale : pixels par unité, pour des bords lisses.
inline float outfit_cover(int outfit, float x, float y, float scale, uint32_t *color) {
    auto edge = [&](float d) { return eye_edge(d * scale); };
    float ax = fabsf(x);
    switch (outfit) {
        case OUTFIT_GLASSES: {
            if (y < -60 || y > 60) return 0;
            float lens = box_distance(ax - 84, y, 74, 50, 30), bridge = box_distance(x, y + 18, 14, 4, 2), arm = box_distance(ax - 176, y + 22, 24, 4, 2);
            float frame = fmaxf(edge(fabsf(lens + 3) - 3), fmaxf(edge(bridge), edge(arm)));
            if (frame > 0.02f) {
                *color = 0xF5F5F7;
                return frame;
            }
            float shine = fabsf((ax - 84) * (x < 0 ? -1 : 1) + y * 0.7f + 20);  // reflet en biais
            *color = shine < 9 ? 0x6A6A78 : 0x101016;
            return 0.84f * edge(lens + 5);
        }
        case OUTFIT_HAT: {
            if (y > -72) return 0;
            float ball = edge(sqrtf((x - 50) * (x - 50) + (y + 142) * (y + 142)) - 13), band = edge(box_distance(x, y + 88, 82, 13, 13));
            if (fmaxf(ball, band) > 0.02f) {
                *color = 0xF5F5F7;
                return fmaxf(ball, band);
            }
            *color = y > -118 && x > 20 ? 0xC2142A : 0xE0213A;
            return edge(triangle_distance(x, y, -70, -90, 50, -146, 70, -90));
        }
        case OUTFIT_EARS: {
            if (y > -44) return 0;
            float outer = edge(triangle_distance(ax, y, 40, -50, 112, -132, 134, -50)), inner = edge(triangle_distance(ax, y, 66, -58, 108, -112, 120, -58));
            *color = inner > 0.5f ? 0xFFB3C2 : OUTFIT_ACCENT;
            return outer;
        }
        case OUTFIT_BOW: {
            if (y < 80) return 0;
            float knot = edge(box_distance(x, y - 110, 11, 13, 5));
            if (knot > 0.02f) {
                *color = 0xF5F5F7;
                return knot;
            }
            *color = OUTFIT_ACCENT;
            return edge(triangle_distance(ax, y, 4, 110, 58, 84, 58, 136));
        }
        case OUTFIT_HEADPHONES: {
            float cup = edge(box_distance(ax - 190, y, 22, 48, 16)), pad = edge(box_distance(ax - 178, y, 6, 34, 6));
            if (cup > 0.02f) {
                *color = pad > 0.5f ? OUTFIT_ACCENT : 0xB3B3BE;
                return cup;
            }
            if (y > -30) return 0;
            float nx = x / 190, ny = y / 116, d = fabsf(sqrtf(nx * nx + ny * ny) - 1) * 130;
            *color = 0xB3B3BE;
            return edge(d - 7);
        }
        default: return 0;
    }
}
