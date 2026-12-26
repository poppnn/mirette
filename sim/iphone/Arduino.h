// Juste assez d'Arduino et de FreeRTOS pour faire tourner src/ancs.cpp sur PC.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>

inline uint32_t fake_ms = 1000;
inline uint32_t millis() { return fake_ms; }

struct FakeQueue {
    size_t size;
    std::deque<std::vector<uint8_t>> items;
};
typedef FakeQueue *QueueHandle_t;
inline QueueHandle_t xQueueCreate(int, size_t size) { return new FakeQueue{size, {}}; }
inline void xQueueSend(QueueHandle_t q, const void *item, int) { q->items.emplace_back((const uint8_t *)item, (const uint8_t *)item + q->size); }
inline void xQueueReset(QueueHandle_t q) { q->items.clear(); }
inline bool xQueueReceive(QueueHandle_t q, void *item, int) {
    if (q->items.empty()) return false;
    memcpy(item, q->items.front().data(), q->size);
    q->items.pop_front();
    return true;
}
