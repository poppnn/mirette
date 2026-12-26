// Dessin des yeux du compagnon, pixel par pixel et lissé, sans dépendance matérielle.
#pragma once
#include <math.h>
#include <stdint.h>

enum EyeStyle { EYES_CAPSULE, EYES_SQUARE, EYES_PUPIL, EYE_STYLES };
enum Mood { MOOD_NEUTRAL, MOOD_HAPPY, MOOD_SURPRISED, MOOD_CURIOUS, MOOD_GRUMPY, MOOD_SLEEPY, MOOD_DANCE, MOODS };

struct Face {
    float width, height;  // échelle par rapport au style
    float lid;            // paupière du haut, 0..1 de la hauteur
    float tilt;           // pente de la paupière, positive = sourcils froncés
    float cheek;          // joue qui remonte, 0..1 de la hauteur
    float uneven;         // un œil plus grand que l'autre
};

static const Face FACES[MOODS] = {
    {1.00f, 1.00f, 0.00f, 0.00f, 0.00f, 0.00f},
    {1.08f, 0.92f, 0.00f, 0.00f, 0.58f, 0.00f},
    {1.12f, 1.20f, 0.00f, 0.00f, 0.00f, 0.00f},
    {1.00f, 1.00f, 0.00f, 0.00f, 0.00f, 0.24f},
    {1.04f, 0.90f, 0.28f, 0.42f, 0.00f, 0.00f},
    {1.08f, 0.80f, 0.66f, 0.00f, 0.00f, 0.00f},
    {1.04f, 1.00f, 0.00f, 0.00f, 0.00f, 0.00f},
};

struct EyeShape { float w, h, r; };
static const EyeShape EYE_SHAPES[EYE_STYLES] = {{104, 152, 52}, {130, 130, 34}, {142, 142, 71}};

// Ce qui bouge à l'intérieur de l'œil
enum EyeEffect { FX_NONE, FX_SHEEN, FX_BARS, FX_RIPPLE, FX_HEART, FX_SPIRAL };
static const int EYE_BARS = 5;

struct Eye {
    float cx, cy;
    int side;  // -1 à gauche, 1 à droite
    float w, h, r, lid, tilt, cheek;
    float pupil_x, pupil_y, pupil_r;  // rayon nul = pas de pupille
    EyeEffect effect;
    float amount, time;     // force de l'effet 0..1, secondes
    float bars[EYE_BARS];   // niveaux 0..1 de FX_BARS
};

inline float eye_edge(float distance) { return distance < -0.5f ? 1 : distance > 0.5f ? 0 : 0.5f - distance; }

// Distance au bord d'un cœur haut d'environ 1, pointe en (0, 0), y vers le haut (formule d'Inigo Quilez).
inline float heart_distance(float x, float y) {
    x = fabsf(x);
    if (x + y > 1) return sqrtf((x - 0.25f) * (x - 0.25f) + (y - 0.75f) * (y - 0.75f)) - 0.35355f;
    float m = 0.5f * fmaxf(x + y, 0), a = x * x + (y - 1) * (y - 1), b = (x - m) * (x - m) + (y - m) * (y - m);
    return sqrtf(fminf(a, b)) * (x > y ? 1 : -1);
}

// Luminosité de l'œil en ce point, 0..1 ; shine reçoit la part de blanc ajoutée.
inline float eye_inside(const Eye &e, float dx, float dy, float *shine) {
    const float DIM = 0.3f, TURN = 2 * (float)M_PI;
    switch (e.effect) {
        case FX_SHEEN: {  // reflet en biais qui passe toutes les 4 secondes
            float at = (fmodf(e.time, 4) * 2 - 1) * e.w, d = fabsf(dx + dy * 0.45f - at) / (e.w * 0.13f);
            *shine = d < 1 ? 0.55f * (1 - d) : 0;
            return 1;
        }
        case FX_BARS: {
            float place = fminf(EYE_BARS - 0.001f, fmaxf(0, (dx / e.w + 0.5f) * EYE_BARS)), width = e.w / EYE_BARS;
            int i = (int)place;
            float side = eye_edge((fabsf(place - i - 0.5f) - 0.38f) * width), top = eye_edge(e.h * (0.5f - e.bars[i]) - dy);
            return DIM + (1 - DIM) * side * top;
        }
        case FX_RIPPLE: {  // ondes qui partent du centre
            float d = sqrtf((dx - e.pupil_x) * (dx - e.pupil_x) + (dy - e.pupil_y) * (dy - e.pupil_y));
            return 0.62f + 0.38f * cosf(TURN * (d / (e.w * 0.3f) - e.time * 1.6f));
        }
        case FX_HEART: {
            float seen = e.h * (1 - e.cheek);  // hauteur visible au-dessus de la joue
            float size = fminf(e.w * 0.5f, seen * 0.62f) * (1 + 0.1f * sinf(e.time * 9));
            float y = 0.55f - (dy + e.cheek * e.h / 2) / size;
            return 1 - 0.9f * eye_edge(heart_distance(dx / size, y) * size);
        }
        case FX_SPIRAL: {
            float d = sqrtf(dx * dx + dy * dy);
            return 0.62f + 0.38f * cosf(atan2f(dy, dx) + TURN * (d / (e.w * 0.28f) - e.time * 1.2f));
        }
        default: return 1;
    }
}

// Part du pixel couverte par l'œil ; glint reçoit celle du reflet.
inline float eye_cover(const Eye &e, float x, float y, float *glint) {
    *glint = 0;
    float dx = x - e.cx, dy = y - e.cy;
    float r = fminf(e.r, fminf(e.w, e.h) / 2);
    float qx = fabsf(dx) - (e.w / 2 - r), qy = fabsf(dy) - (e.h / 2 - r);
    if (qx > r + 1 || qy > r + 1) return 0;
    float mx = fmaxf(qx, 0), my = fmaxf(qy, 0);
    float cover = eye_edge((mx > 0 && my > 0 ? sqrtf(mx * mx + my * my) : fmaxf(qx, qy)) - r);
    if (cover <= 0) return 0;
    if (e.lid > 0.01f || e.tilt > 0.01f) cover *= eye_edge(-e.h / 2 + e.lid * e.h - e.side * e.tilt * dx - dy);
    if (e.cheek > 0.01f) {
        float R = e.w * 0.8f, cy = e.h / 2 + R - e.cheek * e.h;
        cover *= eye_edge(R - sqrtf(dx * dx + (dy - cy) * (dy - cy)));
    }
    if (e.pupil_r > 0) {
        float px = dx - e.pupil_x, py = dy - e.pupil_y;
        float gx = px + e.pupil_r * 0.35f, gy = py + e.pupil_r * 0.38f;
        *glint = cover * eye_edge(sqrtf(gx * gx + gy * gy) - e.pupil_r * 0.3f);
        cover *= 1 - eye_edge(sqrtf(px * px + py * py) - e.pupil_r);
    }
    if (e.effect == FX_NONE || cover <= 0) return cover;
    float shine = 0, light = eye_inside(e, dx, dy, &shine);
    *glint = fmaxf(*glint, cover * shine * e.amount);
    return cover * (1 - (1 - light) * e.amount);
}
