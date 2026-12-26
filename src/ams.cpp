// Télécommande de l'iPhone par Apple Media Service (Bluetooth LE).
// L'écran s'annonce, l'iPhone s'y connecte, puis l'écran lit le service de l'iPhone.
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <mutex>
#include <sys/time.h>
#include "ams_protocol.h"
#include "ancs.h"
#include "phone_protocol.h"

static const NimBLEUUID AMS_SERVICE("89D3502B-0F36-433A-8EF4-C502AD55F8DC");
static const NimBLEUUID AMS_REMOTE_COMMAND("9B3C81D8-57B1-4A8A-B8DF-0E56F7CA51C2");
static const NimBLEUUID AMS_ENTITY_UPDATE("2F7CABCE-808D-411F-9A0C-BB92BA96C102");

// Un nouveau téléphone n'est accepté que juste après l'allumage : un inconnu à côté ne peut pas s'appairer.
static const uint32_t PAIR_WINDOW_MS = 120000;
static volatile bool pairing_open = true;

static const MediaState EMPTY = {false, false, 0, 0, 0, 0, -1, "", ""};
static MediaState state = EMPTY;
static float target_volume = -1;
static std::mutex state_mutex;

static QueueHandle_t commands;
static NimBLEServer *server;
static volatile uint16_t secured_conn = BLE_HS_CONN_HANDLE_NONE;
static volatile bool forget_requested = false;

static void on_entity_update(NimBLERemoteCharacteristic *, uint8_t *data, size_t len, bool) {
    std::lock_guard<std::mutex> lock(state_mutex);
    ams_apply(state, data, len, millis());
}

struct ServerCallbacks : NimBLEServerCallbacks {
    void onConnect(NimBLEServer *, NimBLEConnInfo &info) override {
        pairing_open = NimBLEDevice::getNumBonds() == 0 || millis() < PAIR_WINDOW_MS;
        NimBLEDevice::setSecurityAuth(pairing_open, false, true);
        NimBLEDevice::startSecurity(info.getConnHandle());
    }
    void onAuthenticationComplete(NimBLEConnInfo &info) override {
        if (info.isEncrypted() && (pairing_open || info.isBonded())) secured_conn = info.getConnHandle();
        else server->disconnect(info.getConnHandle());
    }
    void onDisconnect(NimBLEServer *, NimBLEConnInfo &, int) override {
        secured_conn = BLE_HS_CONN_HANDLE_NONE;
        std::lock_guard<std::mutex> lock(state_mutex);
        state = EMPTY;
        target_volume = -1;
    }
};

// L'heure de l'iPhone est locale : on la range comme si c'était de l'UTC, pour ne jamais parler de fuseau.
static void on_time(NimBLERemoteCharacteristic *, uint8_t *data, size_t len, bool) {
    ClockTime t;
    tm fields = {};
    if (!cts_parse(data, len, &t, &fields.tm_sec)) return;
    fields.tm_year = t.year - 1900;
    fields.tm_mon = t.month - 1;
    fields.tm_mday = t.day;
    fields.tm_hour = t.hour;
    fields.tm_min = t.minute;
    timeval now = {mktime(&fields), 0};
    settimeofday(&now, nullptr);
}

bool clock_now(ClockTime *t) {
    time_t now = time(nullptr);
    tm f;
    gmtime_r(&now, &f);
    *t = {f.tm_year + 1900, f.tm_mon + 1, f.tm_mday, f.tm_hour, f.tm_min};
    return t->year >= 2024;
}

static void subscribe_time(NimBLEClient *client) {
    NimBLERemoteService *service = client->getService(NimBLEUUID((uint16_t)0x1805));
    auto *current = service ? service->getCharacteristic(NimBLEUUID((uint16_t)0x2A2B)) : nullptr;
    if (!current) return;
    NimBLEAttValue value = current->readValue();
    on_time(nullptr, (uint8_t *)value.data(), value.size(), false);
    current->subscribe(true, on_time);  // changement d'heure ou de fuseau
}

// Renvoie la caractéristique de commande, ou nullptr si l'iPhone n'est pas prêt.
static NimBLERemoteCharacteristic *subscribe(uint16_t conn, NimBLEClient *client) {
    NimBLERemoteService *service = client ? client->getService(AMS_SERVICE) : nullptr;
    if (!service) return nullptr;
    auto *remote = service->getCharacteristic(AMS_REMOTE_COMMAND);
    auto *update = service->getCharacteristic(AMS_ENTITY_UPDATE);
    if (!remote || !update || !update->subscribe(true, on_entity_update)) return nullptr;

    const uint8_t player[] = {AMS_PLAYER, PLAYER_PLAYBACK, PLAYER_VOLUME};
    const uint8_t track[] = {AMS_TRACK, TRACK_ARTIST, TRACK_TITLE, TRACK_DURATION};
    if (!update->writeValue(player, sizeof(player), true) || !update->writeValue(track, sizeof(track), true)) return nullptr;

    std::lock_guard<std::mutex> lock(state_mutex);
    if (secured_conn != conn) return nullptr;  // parti pendant la découverte
    state.connected = true;
    return remote;
}

// Envoie un cran de volume et attend que l'iPhone confirme le changement.
static void step_volume(NimBLERemoteCharacteristic *remote) {
    static VolumeStepper stepper;
    float current, target;
    {
        std::lock_guard<std::mutex> lock(state_mutex);
        current = state.volume;
        target = target_volume;
    }
    int direction = stepper.next(current, target);
    bool done = direction == 0;
    if (!done) {
        uint8_t cmd = direction > 0 ? CMD_VOLUME_UP : CMD_VOLUME_DOWN;
        done = !remote->writeValue(&cmd, 1, true);
        bool changed = false;
        for (int i = 0; i < 30 && !done && !changed; i++) {
            delay(20);
            std::lock_guard<std::mutex> lock(state_mutex);
            changed = state.volume != current;
        }
        done = done || !changed;
    }
    if (done) {
        std::lock_guard<std::mutex> lock(state_mutex);
        if (target_volume == target) target_volume = -1;  // sinon l'utilisateur a rebougé le curseur
    }
}

static void media_task(void *) {
    uint16_t active = BLE_HS_CONN_HANDLE_NONE;
    NimBLERemoteCharacteristic *remote = nullptr;
    NimBLEClient *client = nullptr;
    uint32_t ancs_tried = 0;
    int failures = 0;
    for (;;) {
        uint8_t cmd;
        bool has_cmd = xQueueReceive(commands, &cmd, pdMS_TO_TICKS(50));

        if (forget_requested) {
            forget_requested = false;
            if (active != BLE_HS_CONN_HANDLE_NONE) server->disconnect(active);
            delay(300);
            NimBLEDevice::deleteAllBonds();
        }
        uint16_t conn = secured_conn;
        if (conn != active) {
            active = conn;
            remote = nullptr;
            failures = 0;
            ancs_reset();
        }
        if (active == BLE_HS_CONN_HANDLE_NONE) continue;
        if (!remote) {
            client = server->getClient(active);  // efface les services déjà lus : une fois par essai, jamais ailleurs
            remote = subscribe(active, client);
            if (!remote) {
                // Pas un iPhone : on libère la place, sinon le vrai ne peut plus se connecter.
                if (++failures == 5) server->disconnect(active);
                delay(1000);
                continue;
            }
            subscribe_time(client);
            ancs_tried = 0;
            continue;
        }
        if (has_cmd) remote->writeValue(&cmd, 1, true);
        step_volume(remote);
        // L'iPhone demande une fois l'autorisation : on réessaie tant qu'elle n'est pas donnée.
        if (!ancs_ready() && (setting(SET_CALLS) || setting(SET_NOTIFS)) && (!ancs_tried || millis() - ancs_tried > 15000)) {
            ancs_tried = millis();
            ancs_subscribe(client);
        }
        ancs_poll();
    }
}

void media_begin() {
    commands = xQueueCreate(8, sizeof(uint8_t));
    NimBLEDevice::init("Mirette");
    NimBLEDevice::setMTU(247);
    NimBLEDevice::setSecurityAuth(true, false, true);
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);

    static ServerCallbacks callbacks;
    server = NimBLEDevice::createServer();
    server->setCallbacks(&callbacks, false);
    server->advertiseOnDisconnect(true);

    // « Service solicitation » (0x15) : c'est ce qui fait apparaître l'écran dans Réglages > Bluetooth.
    NimBLEAdvertisementData adv;
    adv.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
    uint8_t solicit[18] = {17, 0x15};
    memcpy(solicit + 2, AMS_SERVICE.getValue(), 16);
    adv.addData(solicit, sizeof(solicit));
    adv.setAppearance(0x0180);  // télécommande
    NimBLEAdvertisementData scan;
    scan.setName("Mirette");

    NimBLEAdvertising *advertising = NimBLEDevice::getAdvertising();
    advertising->setAdvertisementData(adv);
    advertising->setScanResponseData(scan);
    advertising->start();

    xTaskCreatePinnedToCore(media_task, "media", 7168, nullptr, 1, nullptr, 0);
}

MediaState media_get() {
    std::lock_guard<std::mutex> lock(state_mutex);
    MediaState s = state;
    if (target_volume >= 0) s.volume = target_volume;  // le curseur reste où l'utilisateur l'a posé
    return s;
}

void media_command(MediaCommand cmd) {
    uint8_t c = cmd;
    if (media_get().connected) xQueueSend(commands, &c, 0);
}

void media_set_volume(float volume) {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (state.connected) target_volume = volume;
}

void media_forget() { forget_requested = true; }
