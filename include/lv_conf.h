// Seulement ce qui diffère des valeurs par défaut de LVGL 9.3.
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_DEF_REFR_PERIOD 16  // 60 images par seconde au plus

// malloc du système : les gros blocs partent en PSRAM sur l'ESP32.
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#define LV_BUILD_EXAMPLES 0
#define LV_USE_QRCODE 1
#define LV_GRADIENT_MAX_STOPS 7  // arc-en-ciel du curseur de teinte
#define LV_USE_FONT_PLACEHOLDER 0  // un emoji disparaît du titre au lieu de laisser un cadre vide

#endif
