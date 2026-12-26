// Barre LED Govee H7090 en Bluetooth. Adapté de poppnn/m5dial-music.
// Reliée en permanence tant que l'option est active : la barre reprend sa couleur dès que la voiture démarre.
#include <Arduino.h>
#include <NimBLEDevice.h>
#include "app.h"
#include "govee.h"

static const char *SERVICE = "00010203-0405-0607-0809-0a0b0c0d1910";
static const char *COMMANDS = "00010203-0405-0607-0809-0a0b0c0d2b11";
// Recherche fréquente les 2 premières minutes, puis plus rare : chaque scan prend du temps radio à l'iPhone.
static const uint32_t SCAN_FAST_MS = 8000, SCAN_SLOW_MS = 30000, FAST_FOR_MS = 120000, KEEP_ALIVE_MS = 2000;

static volatile bool enabled = false, found = false;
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

static bool send(std::initializer_list<uint8_t> payload) {
    uint8_t frame[20];
    govee_frame(frame, payload.begin(), payload.size());
    return remote->writeValue(frame, sizeof(frame), false);
}

// Envoie une différence à la fois, retentée au tour suivant si l'envoi échoue. Éteinte, la barre ne reçoit rien
// d'autre : une couleur la rallumerait.
static bool send_change() {
    int on = setting(SET_LED_ON), level = led_bar_level(setting(SET_LED_LEVEL));
    uint32_t color = led_color();
    if (on != sent_on) {
        if (!send({0x33, 0x01, (uint8_t)on})) return false;
        sent_on = on;
        sent_color = sent_level = -1;
    } else if (on && sent_color != color) {
        uint8_t r = color >> 16, g = color >> 8, b = color;
        bool sent = send({0x33, 0x05, 0x02, r, g, b});
        sent &= send({0x33, 0x05, 0x15, 0x01, r, g, b, 0, 0, 0, 0, 0, 0xFF, 0x7F});  // format des modèles à segments
        if (!sent) return false;
        sent_color = color;
    } else if (on && sent_level != level) {
        if (!send({0x33, 0x04, (uint8_t)level})) return false;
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
    uint32_t lost_at = millis(), scanned_at = lost_at - SCAN_FAST_MS, alive_at = 0;
    for (;; delay(60)) {  // 16 trames par seconde au plus
        uint32_t now = millis();
        if (remote && client->isConnected()) {
            if (!enabled) client->disconnect();
            else if (send_change() || now - alive_at > KEEP_ALIVE_MS) {
                if (now - alive_at > KEEP_ALIVE_MS) send({0xAA, 0x01});  // sans ce signe de vie, la barre raccroche
                alive_at = now;
            }
            continue;
        }
        if (remote || !enabled) lost_at = now;  // vient d'être perdue : recherche fréquente à nouveau
        remote = nullptr;
        status = enabled ? LED_SEARCHING : LED_OFF;
        if (!enabled) continue;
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
        } else if (!scan->isScanning() && now - scanned_at > (now - lost_at < FAST_FOR_MS ? SCAN_FAST_MS : SCAN_SLOW_MS)) {
            scanned_at = now;
            scan->start(4000, false);
        }
    }
}

void led_enable(bool on) {
    static bool started = false;
    enabled = on;
    if (on && !started) started = xTaskCreatePinnedToCore(led_task, "leds", 5120, nullptr, 1, nullptr, 0) == pdPASS;
}

LedStatus led_status() { return status; }
