// Tous les réglages, décrits une seule fois : l'écran, la page web et la mémoire s'en servent.
#pragma once
#include <string.h>

enum SettingId {
    SET_ACCENT, SET_EYES, SET_OUTFIT,
    SET_DAY, SET_NIGHT_MODE, SET_NIGHT, SET_NIGHT_FROM, SET_NIGHT_TO,
    SET_CLOCK, SET_CALLS, SET_NOTIFS,
    SET_MIC, SET_BOND, SET_LED,
    SET_PAGE_SPECTRUM, SET_PAGE_DECIBELS, SET_PAGE_COMPANION,
    SET_LED_ON, SET_LED_COLOR, SET_LED_HUE, SET_LED_LEVEL,
    SETTING_COUNT
};

struct Setting {
    const char *key, *group, *label;
    int min, max, fallback;
    const char *names;  // choix séparés par « | », ou nullptr pour un nombre
};

static const Setting SETTINGS[SETTING_COUNT] = {
    {"accent", "Style", "Couleur", 0, 5, 0, "Ember|Ocean|Lime|Gold|Rose|Mono"},
    {"yeux", "Style", "Yeux", 0, 2, 0, "Capsules|Carrés|Pupilles"},
    {"tenue", "Style", "Tenue", 0, 6, 1, "Aucune|Saison|Lunettes|Bonnet|Oreilles|Nœud pap|Casque"},
    {"lum", "Écran", "Luminosité", 5, 100, 80, nullptr},
    {"nuit", "Écran", "Mode nuit", 0, 2, 1, "Jamais|Auto|Toujours"},
    {"lumnuit", "Écran", "La nuit", 5, 100, 25, nullptr},
    {"nuitde", "Écran", "Nuit à partir de (heure)", 0, 23, 21, nullptr},
    {"nuita", "Écran", "Nuit jusqu'à (heure)", 0, 23, 7, nullptr},
    {"heure", "iPhone", "Heure", 0, 1, 1, "Non|Oui"},
    {"appels", "iPhone", "Appels", 0, 1, 1, "Non|Oui"},
    {"notifs", "iPhone", "Notifs", 0, 2, 1, "Non|Nom|Texte"},
    {"micro", "Options", "Micro", 0, 1, 0, "Sans|Avec"},
    {"humeur", "Options", "Humeur", 0, 1, 1, "Non|Oui"},
    {"led", "Options", "LED Govee", 0, 1, 0, "Non|Oui"},
    {"pgspectre", "Pages", "Page Spectre", 0, 1, 1, "Non|Oui"},
    {"pgdb", "Pages", "Page Décibels", 0, 1, 1, "Non|Oui"},
    {"pgyeux", "Pages", "Page Compagnon", 0, 1, 1, "Non|Oui"},
    {"ledon", "LED Govee", "Allumées", 0, 1, 1, "Non|Oui"},
    {"ledcoul", "LED Govee", "Couleur", 0, 9, 0, "Blanc|Rouge|Orange|Jaune|Vert|Cyan|Bleu|Violet|Rose|Teinte libre"},
    {"ledteinte", "LED Govee", "Teinte libre", 0, 359, 0, nullptr},
    {"ledlum", "LED Govee", "Intensité", 5, 100, 100, nullptr},
};

// Fournis par la carte (ou la simulation) : valeurs gardées à l'extinction
int pref_get(const char *key, int fallback);
void pref_set(const char *key, int value);

void settings_load();
int setting(SettingId id);
bool setting_valid(SettingId id, int value);
void setting_preview(SettingId id, int value);  // pendant qu'on fait glisser un curseur : pas enregistré
bool setting_set(SettingId id, int value);      // false si hors limites, et rien ne change

// Copie le choix numéro index de « a|b|c ».
inline void setting_name(SettingId id, int index, char *out, size_t size) {
    const char *from = SETTINGS[id].names;
    for (; index > 0 && from; index--) from = strchr(from, '|') ? strchr(from, '|') + 1 : nullptr;
    size_t n = from ? strcspn(from, "|") : 0;
    if (n >= size) n = size - 1;
    memcpy(out, from ? from : "", n);
    out[n] = 0;
}

// La nuit peut passer minuit (21 h à 7 h) ou non (0 h à 6 h).
inline bool night_hour(int hour, int from, int to) {
    return from <= to ? hour >= from && hour < to : hour >= from || hour < to;
}
