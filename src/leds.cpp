// Barre LED Govee H7090 en Bluetooth. Adapté de poppnn/m5dial-music.
// Reliée seulement quand la page LED est ouverte : la barre n'accepte qu'une connexion, le M5Dial doit pouvoir s'en servir.
#include <Arduino.h>
#include <NimBLEDevice.h>
#include "app.h"
#include "govee.h"

static const char *SERVICE = "00010203-0405-0607-0809-0a0b0c0d1910";
static const char *COMMANDS = "00010203-0405-0607-0809-0a0b0c0d2b11";
static const uint32_t STAY_MS = 20000, SCAN_EVERY_MS = 8000;

static volatile bool page_open = false, found = false;
static volatile uint32_t left_at = 0;
static volatile LedStatus status = LED_OFF;
static NimBLEAddress address;
static NimBLERemoteCharacteristic *remote = nullptr;
static int sent_on = -1, sent_level = -1;
static int64_t sent_color = -1;

struct ScanCallbacks : NimBLEScanCallbacks {
    void onResult(const NimBLEAdvertisedDevice *device) override {
        if (device->getName().find("H7090") == std::string::npos) return;
        address = device->getAddress();
        found = true;
        NimBLEDevice::getScan()->stop();
    }
};

static void send(std::initializer_list<uint8_t> payload) {
    uint8_t frame[20];
    govee_frame(frame, payload.begin(), payload.size());
    remote->writeValue(frame, sizeof(frame), false);
}

// Envoie une différence à la fois. Éteinte, la barre ne reçoit rien d'autre : une couleur la rallumerait.
static bool send_change() {
    int on = setting(SET_LED_ON), level = led_bar_level(setting(SET_LED_LEVEL));
    uint32_t color = led_color();
    if (on != sent_on) {
        send({0x33, 0x01, (uint8_t)on});
        sent_on = on;
        sent_color = sent_level = -1;
    } else if (on && sent_color != color) {
        uint8_t r = color >> 16, g = color >> 8, b = color;
        send({0x33, 0x05, 0x02, r, g, b});
        send({0x33, 0x05, 0x15, 0x01, r, g, b, 0, 0, 0, 0, 0, 0xFF, 0x7F});  // format des modèles à segments
        sent_color = color;
    } else if (on && sent_level != level) {
        send({0x33, 0x04, (uint8_t)level});
        sent_level = level;
    } else return false;
    return true;
}

static void led_task(void *) {
    static ScanCallbacks callbacks;
    NimBLEScan *scan = NimBLEDevice::getScan();
    scan->setScanCallbacks(&callbacks);
    scan->setActiveScan(true);  // le nom est souvent dans la réponse au scan
    NimBLEClient *client = NimBLEDevice::createClient();
    client->setConnectTimeout(3000);
    uint32_t scanned_at = millis() - SCAN_EVERY_MS;
    for (;; delay(60)) {  // 16 trames par seconde au plus
        bool wanted = page_open || millis() - left_at < STAY_MS;
        if (remote && client->isConnected()) {
            if (!send_change() && !wanted) client->disconnect();
            continue;
        }
        remote = nullptr;
        status = wanted ? LED_SEARCHING : LED_OFF;
        if (!page_open) continue;
        if (found) {
            found = false;
            if (client->connect(address)) {
                NimBLERemoteService *service = client->getService(SERVICE);
                remote = service ? service->getCharacteristic(COMMANDS) : nullptr;
                if (!remote) client->disconnect();
            }
            sent_on = sent_level = -1;
            sent_color = -1;
            if (remote) status = LED_CONNECTED;
        } else if (!scan->isScanning() && millis() - scanned_at > SCAN_EVERY_MS) {
            scanned_at = millis();
            scan->start(4000, false);
        }
    }
}

void led_page(bool open) {
    static bool started = false;
    if (page_open && !open) left_at = millis();
    page_open = open;
    if (open && !started) started = xTaskCreatePinnedToCore(led_task, "leds", 5120, nullptr, 1, nullptr, 0) == pdPASS;
}

LedStatus led_status() { return status; }
