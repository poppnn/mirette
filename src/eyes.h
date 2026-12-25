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
    {1.04f, 0.94f, 0.00f, 0.00f, 0.34f, 0.00f},
};

struct EyeShape { float w, h, r; };
static const EyeShape EYE_SHAPES[EYE_STYLES] = {{84, 128, 42}, {108, 108, 28}, {120, 120, 60}};

struct Eye {
    float cx, cy;
    int side;  // -1 à gauche, 1 à droite
    float w, h, r, lid, tilt, cheek;
    float pupil_x, pupil_y, pupil_r;  // rayon nul = pas de pupille
};

inline float eye_edge(float distance) { return distance < -0.5f ? 1 : distance > 0.5f ? 0 : 0.5f - distance; }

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
    return cover;
}
