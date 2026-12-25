// Ce que chaque carte fournit : board_jc3248.cpp ou board_cyd.cpp, choisi dans platformio.ini.
#pragma once
#include <Arduino.h>

extern const int BOARD_WIDTH, BOARD_HEIGHT, BOARD_BACKLIGHT;

const char *board_begin();  // nullptr, ou ce qui a échoué
void board_draw(int x, int y, int w, int h, uint16_t *pixels, bool last);
bool board_touch(int *x, int *y);
float board_battery();  // volts, 0 si la carte ne le mesure pas
void board_loop();
