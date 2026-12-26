// Faux service de notifications : retient ce que Mirette écrit, et laisse le test répondre à la place de l'iPhone.
#pragma once
#include <functional>
#include "Arduino.h"

struct NimBLERemoteCharacteristic {
    std::function<void(NimBLERemoteCharacteristic *, uint8_t *, size_t, bool)> notify;
    std::vector<uint8_t> written;
    bool subscribe(bool, decltype(notify) callback) {
        notify = callback;
        return true;
    }
    bool writeValue(const uint8_t *data, size_t size, bool) {
        written.assign(data, data + size);
        return true;
    }
};
struct NimBLERemoteService {
    NimBLERemoteCharacteristic source, control, data;
    NimBLERemoteCharacteristic *getCharacteristic(const char *uuid) { return uuid[0] == '9' ? &source : uuid[0] == '6' ? &control : &data; }
};
struct NimBLEClient {
    NimBLERemoteService service;
    NimBLERemoteService *getService(const char *) { return &service; }
};
