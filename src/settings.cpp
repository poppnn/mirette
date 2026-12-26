#include "settings.h"

static volatile int values[SETTING_COUNT];

void settings_load() {
    for (int i = 0; i < SETTING_COUNT; i++) {
        int v = pref_get(SETTINGS[i].key, SETTINGS[i].fallback);
        values[i] = setting_valid((SettingId)i, v) ? v : SETTINGS[i].fallback;
    }
}

int setting(SettingId id) { return values[id]; }
bool setting_valid(SettingId id, int value) { return value >= SETTINGS[id].min && value <= SETTINGS[id].max; }

void setting_preview(SettingId id, int value) {
    if (setting_valid(id, value)) values[id] = value;
}

bool setting_set(SettingId id, int value) {
    if (!setting_valid(id, value)) return false;
    values[id] = value;
    pref_set(SETTINGS[id].key, value);
    return true;
}
