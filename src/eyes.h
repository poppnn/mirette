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

// Distance au bord d'un cercle à partir des carrés : pas de racine, juste à une fraction de pixel près du bord.
struct Circle {
    float r2, inverse;
    explicit Circle(float r = 1) : r2(r * r), inverse(0.5f / r) {}
    float edge(float d2) const { return (d2 - r2) * inverse; }
};

// Angle en fractions de tour, 0..1, à 0,1 degré près.
inline float fast_turn(float y, float x) {
    float ax = fabsf(x), ay = fabsf(y), big = ax > ay ? ax : ay, small = ax > ay ? ay : ax;
    if (big == 0) return 0;
    float q = small / big, q2 = q * q;
    float a = ((-0.0464964749f * q2 + 0.15931422f) * q2 - 0.327622764f) * q2 * q + q;  // atan, en radians
    a *= 0.15915494f;
    if (ay > ax) a = 0.25f - a;
    if (x < 0) a = 0.5f - a;
    return y < 0 ? 1 - a : a;
}

// Distance au bord d'un cœur haut d'environ 1, pointe en (0, 0), y vers le haut (formule d'Inigo Quilez).
inline float heart_distance(float x, float y) {
    x = fabsf(x);
    if (x + y > 1) return sqrtf((x - 0.25f) * (x - 0.25f) + (y - 0.75f) * (y - 0.75f)) - 0.35355f;
    float m = 0.5f * fmaxf(x + y, 0), a = x * x + (y - 1) * (y - 1), b = (x - m) * (x - m) + (y - m) * (y - m);
    return sqrtf(fminf(a, b)) * (x > y ? 1 : -1);
}

// Tables communes : racine carrée (en demi-pixels, tous les 8) et onde lumineuse sur 256 pas.
struct EyeTables {
    uint8_t root[2100];
    float wave[256];
    EyeTables() {
        for (int i = 0; i < 2100; i++) root[i] = (uint8_t)fminf(255, sqrtf(i * 8 + 4) * 2);
        for (int i = 0; i < 256; i++) wave[i] = 0.62f + 0.38f * cosf(i * 2 * (float)M_PI / 256);
    }
};
static const EyeTables EYE_TABLES;

// Tout ce qui ne dépend pas du pixel est calculé une fois par image, puis une fois par ligne.
struct EyePainter {
    Eye e;
    float r, inner_w, inner_h;
    Circle corner, cheek, pupil, glint;
    float cheek_y, sheen_at, sheen_scale, bar_scale, bar_width, wave_scale, wave_time;
    float heart_size, heart_y;

    explicit EyePainter(const Eye &eye) : e(eye) {
        r = fminf(e.r, fminf(e.w, e.h) / 2);
        inner_w = e.w / 2 - r;
        inner_h = e.h / 2 - r;
        corner = Circle(r);
        float cheek_r = e.w * 0.8f;
        cheek = Circle(cheek_r);
        cheek_y = e.h / 2 + cheek_r - e.cheek * e.h;
        pupil = Circle(fmaxf(e.pupil_r, 1));
        glint = Circle(fmaxf(e.pupil_r * 0.3f, 1));
        sheen_at = (fmodf(e.time, 4) * 2 - 1) * e.w;  // reflet en biais qui passe toutes les 4 secondes
        sheen_scale = 1 / (e.w * 0.13f);
        bar_scale = EYE_BARS / e.w;
        bar_width = e.w / EYE_BARS;
        bool ripple = e.effect == FX_RIPPLE;
        wave_scale = 128 / (e.w * (ripple ? 0.3f : 0.28f));  // 256 pas par onde, distances en demi-pixels
        wave_time = fmodf(e.time * (ripple ? 1.6f : 1.2f), 1) * 256;
        float seen = e.h * (1 - e.cheek);  // hauteur visible au-dessus de la joue
        heart_size = fminf(e.w * 0.5f, seen * 0.62f) * (1 + 0.1f * sinf(e.time * 9));
        heart_y = e.cheek * e.h / 2;
    }

    // Luminosité de l'œil en ce point, 0..1 ; shine reçoit la part de blanc ajoutée.
    inline float inside(float dx, float dy, float *shine) const {
        const float DIM = 0.3f;
        switch (e.effect) {
            case FX_SHEEN: {
                float d = fabsf(dx + dy * 0.45f - sheen_at) * sheen_scale;
                if (d < 1) *shine = 0.55f * (1 - d);
                return 1;
            }
            case FX_BARS: {
                float place = dx * bar_scale + EYE_BARS / 2.0f;
                int i = place <= 0 ? 0 : place >= EYE_BARS ? EYE_BARS - 1 : (int)place;
                float side = eye_edge((fabsf(place - i - 0.5f) - 0.38f) * bar_width);
                return DIM + (1 - DIM) * side * eye_edge(e.h * (0.5f - e.bars[i]) - dy);
            }
            case FX_RIPPLE: {  // ondes qui partent du centre
                float px = dx - e.pupil_x, py = dy - e.pupil_y;
                int i = (int)(px * px + py * py) >> 3;
                return EYE_TABLES.wave[(int)(EYE_TABLES.root[i < 2099 ? i : 2099] * wave_scale - wave_time + 256) & 255];
            }
            case FX_HEART: {
                float x = dx / heart_size, y = 0.55f - (dy + heart_y) / heart_size;
                if (fabsf(x) > 0.7f || y < -0.1f || y > 1.2f) return 1;
                return 1 - 0.9f * eye_edge(heart_distance(x, y) * heart_size);
            }
            case FX_SPIRAL: {
                int i = (int)(dx * dx + dy * dy) >> 3;
                return EYE_TABLES.wave[(int)(EYE_TABLES.root[i < 2099 ? i : 2099] * wave_scale + fast_turn(dy, dx) * 256 - wave_time + 256) & 255];
            }
            default: return 1;
        }
    }

    // Appelle put(x, part de couleur, part de blanc) pour les pixels de la ligne y entre x1 et x2.
    template <class Put> inline void row(int y, int x1, int x2, Put &&put) const {
        float dy = y - e.cy, iy = fabsf(dy) - inner_h;
        if (iy > r + 1) return;
        int from = (int)floorf(e.cx - e.w / 2 - 1), to = (int)ceilf(e.cx + e.w / 2 + 1);
        if (from < x1) from = x1;
        if (to > x2) to = x2;
        bool lids = e.lid > 0.01f || e.tilt > 0.01f, cheeks = e.cheek > 0.01f, has_pupil = e.pupil_r > 0, fx = e.effect != FX_NONE;
        float lid_base = -e.h / 2 + e.lid * e.h - dy, lid_slope = -e.side * e.tilt, cheek_dy2 = (dy - cheek_y) * (dy - cheek_y);
        float py = dy - e.pupil_y, gy = py + e.pupil_r * 0.38f;
        for (int x = from; x <= to; x++) {
            float dx = x - e.cx, ix = fabsf(dx) - inner_w;
            float cover = eye_edge(ix > 0 && iy > 0 ? corner.edge(ix * ix + iy * iy) : (ix > iy ? ix : iy) - r);
            if (cover <= 0) continue;
            if (lids) cover *= eye_edge(lid_base + lid_slope * dx);
            if (cheeks) cover *= eye_edge(-cheek.edge(dx * dx + cheek_dy2));
            if (cover <= 0) continue;
            float white = 0;
            if (has_pupil) {
                float px = dx - e.pupil_x, gx = px + e.pupil_r * 0.35f;
                white = cover * eye_edge(glint.edge(gx * gx + gy * gy));
                cover *= 1 - eye_edge(pupil.edge(px * px + py * py));
            }
            if (fx && cover > 0) {
                float shine = 0, light = inside(dx, dy, &shine);
                if (shine > 0) white = fmaxf(white, cover * shine * e.amount);
                cover *= 1 - (1 - light) * e.amount;
            }
            put(x, cover, white);
        }
    }
};
