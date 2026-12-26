// Ce que la carte fournit (board_jc3248.cpp).
#pragma once
#include <Arduino.h>

extern const int BOARD_BACKLIGHT, BOARD_MIC_SCK, BOARD_MIC_WS, BOARD_MIC_SD;

const char *board_begin();  // nullptr, ou ce qui a échoué
void board_show(const uint16_t *frame);  // image 480x320, à ne plus toucher jusqu'au prochain appel
bool board_touch(int *x, int *y);
