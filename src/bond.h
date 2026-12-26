// Le lien avec Mirette, gardé d'un trajet à l'autre : 0 à 1000 points.
#pragma once
#include <stdint.h>

struct ClockTime { int year, month, day, hour, minute; };

// Jours depuis le 1er mars de l'an 0 (calendrier grégorien) : seules les différences comptent.
inline int day_number(const ClockTime &t) {
    int y = t.month <= 2 ? t.year - 1 : t.year, m = (t.month + 9) % 12;
    return 365 * y + y / 4 - y / 100 + y / 400 + (m * 306 + 5) / 10 + t.day - 1;
}

struct Bond {
    int points = 200;
    int last_day = 0;  // dernier jour où elle a été vue, 0 = inconnu

    void add(int n) { points = points + n < 0 ? 0 : points + n > 1000 ? 1000 : points + n; }

    // Deux jours d'absence ne comptent pas. Au-delà, -10 par jour, -200 au plus.
    void see(int today) {
        int missed = last_day ? today - last_day - 2 : 0;
        if (missed > 0) add(missed > 20 ? -200 : -10 * missed);
        last_day = today;
    }
    int level() const { return points < 150 ? 0 : points < 450 ? 1 : points < 800 ? 2 : 3; }
    const char *name() const {
        static const char *const NAMES[] = {"Timide", "Amie", "Complice", "Fusion"};
        return NAMES[level()];
    }
};
