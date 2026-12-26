// Appels et notifications de l'iPhone, à n'appeler que depuis media_task.
#pragma once
#include <NimBLEDevice.h>

bool ancs_subscribe(NimBLEClient *client);  // false si l'iPhone n'a pas autorisé les notifications
bool ancs_ready();
void ancs_poll();
void ancs_reset();
