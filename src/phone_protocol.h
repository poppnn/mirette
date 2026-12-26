// iPhone : décodage de l'heure (Current Time Service) et des notifications (ANCS), sans dépendance matérielle.
#pragma once
#include <stddef.h>
#include <string>
#include "bond.h"

inline uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// Trame « Current Time » : année sur 2 octets, mois, jour, heure, minute, seconde...
inline bool cts_parse(const uint8_t *d, size_t len, ClockTime *t, int *second) {
    if (len < 7) return false;
    *t = {d[0] | d[1] << 8, d[2], d[3], d[4], d[5]};
    *second = d[6];
    return t->year >= 2024 && t->month >= 1 && t->month <= 12 && t->day >= 1 && t->day <= 31 && t->hour < 24 && t->minute < 60 && d[6] < 61;
}

// Attributs [numéro][longueur sur 2 octets][texte], rangés par numéro (0 à 3). false tant que la réponse est incomplète.
inline bool ancs_attributes(const uint8_t *p, size_t n, int wanted, std::string *out) {
    size_t i = 0;
    for (int k = 0; k < wanted; k++) {
        if (i + 3 > n) return false;
        size_t len = p[i + 1] | p[i + 2] << 8;
        if (i + 3 + len > n) return false;
        if (p[i] < 4) {
            out[p[i]].assign((const char *)p + i + 3, len);
            for (char &c : out[p[i]]) if ((uint8_t)c < 32) c = ' ';
        }
        i += 3 + len;
    }
    return true;
}
