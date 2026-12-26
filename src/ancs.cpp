// Appels et notifications de l'iPhone (Apple Notification Center Service). Adapté de poppnn/m5dial-music.
// Tout tourne dans media_task : les écritures attendent la réponse de l'iPhone sans figer l'écran.
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <deque>
#include <map>
#include <mutex>
#include <vector>
#include "ancs.h"
#include "app.h"
#include "phone_protocol.h"

static const char *SERVICE = "7905F431-B5CE-4E99-A40F-4B1E122D00D0";
static const char *SOURCE = "9FBF120D-6301-42D9-8C58-25E699A21DBD";
static const char *CONTROL = "69D1D8F3-45E1-49A8-9821-9BBDFDAAD9D9";
static const char *DATA = "22EAC6E9-24D6-4BB5-BE44-B36ACE7C7BFB";
enum : uint8_t { EVENT_ADDED = 0, EVENT_REMOVED = 2, FLAG_SILENT = 1, FLAG_OLD = 4, CATEGORY_CALL = 1 };
enum : uint8_t { GET_NOTIF = 0, GET_APP = 1, DO_ACTION = 2, ATTR_APP = 0, ATTR_TITLE = 1, ATTR_MESSAGE = 3 };

struct Event { uint8_t id, flags, category; uint32_t uid; };

static NimBLERemoteCharacteristic *control = nullptr;
static QueueHandle_t events = nullptr;
static std::mutex received_mutex, phone_mutex;
static std::vector<uint8_t> received;
static PhoneState phone = {};
static std::map<std::string, std::string> app_names;  // identifiant -> nom affiché

// Une seule demande à la fois, la réponse arrive en morceaux sur DATA
static enum { IDLE, WAIT_NOTIF, WAIT_APP } waiting = IDLE;
struct Ask { uint32_t uid; bool call; };
static std::deque<Ask> asks;  // demandes en attente, les appels d'abord
static Ask asked;
static uint32_t asked_at;

struct Call { uint32_t uid; std::string name; };
static std::vector<Call> calls;  // qui sonnent en ce moment, le plus récent à la fin
static int asked_count;
static std::string reply[4];
static volatile int answer = -1;  // 0 refuser, 1 répondre

static void on_source(NimBLERemoteCharacteristic *, uint8_t *d, size_t len, bool) {
    if (len < 8) return;
    Event e = {d[0], d[1], d[2], le32(d + 4)};
    xQueueSend(events, &e, 0);
}

static void on_data(NimBLERemoteCharacteristic *, uint8_t *d, size_t len, bool) {
    std::lock_guard<std::mutex> lock(received_mutex);
    if (received.size() + len < 1024) received.insert(received.end(), d, d + len);
}

static void copy_text(char *to, size_t size, const std::string &from) { snprintf(to, size, "%s", from.c_str()); }

static void publish_call() {
    std::lock_guard<std::mutex> lock(phone_mutex);
    phone.call = !calls.empty();
    if (phone.call) copy_text(phone.caller, sizeof(phone.caller), calls.back().name);
}

static void end_call(uint32_t uid) {
    for (size_t i = calls.size(); i-- > 0;)
        if (calls[i].uid == uid) calls.erase(calls.begin() + i);
    publish_call();
}

void ancs_reset() {
    control = nullptr;
    waiting = IDLE;
    answer = -1;
    asks.clear();
    if (events) xQueueReset(events);
    calls.clear();
    publish_call();
}

bool ancs_ready() { return control != nullptr; }

bool ancs_subscribe(NimBLEClient *client) {
    if (!events) events = xQueueCreate(24, sizeof(Event));
    NimBLERemoteService *service = client->getService(SERVICE);
    if (!service) return false;
    auto *source = service->getCharacteristic(SOURCE), *data = service->getCharacteristic(DATA);
    auto *c = service->getCharacteristic(CONTROL);
    // Les réponses d'abord, puis les annonces : l'ordre recommandé par Apple
    if (!source || !data || !c || !data->subscribe(true, on_data) || !source->subscribe(true, on_source)) return false;
    control = c;
    return true;
}

static bool ask(const std::vector<uint8_t> &request) {
    {
        std::lock_guard<std::mutex> lock(received_mutex);
        received.clear();
    }
    asked_at = millis();
    return control->writeValue(request.data(), request.size(), true);
}

static void ask_next() {
    asked = asks.front();
    asks.pop_front();
    uint32_t uid = asked.uid;
    bool with_message = !asked.call && setting(SET_NOTIFS) == 2;
    std::vector<uint8_t> r = {GET_NOTIF, (uint8_t)uid, (uint8_t)(uid >> 8), (uint8_t)(uid >> 16), (uint8_t)(uid >> 24), ATTR_APP, ATTR_TITLE, 90, 0};
    if (with_message) r.insert(r.end(), {ATTR_MESSAGE, 150, 0});
    asked_count = with_message ? 3 : 2;
    for (auto &text : reply) text.clear();
    if (ask(r)) waiting = WAIT_NOTIF;
}

static void publish_notif() {
    const std::string &id = reply[ATTR_APP];
    auto known = app_names.find(id);
    std::lock_guard<std::mutex> lock(phone_mutex);
    copy_text(phone.app, sizeof(phone.app), known != app_names.end() ? known->second : id.substr(id.rfind('.') + 1));
    copy_text(phone.title, sizeof(phone.title), reply[ATTR_TITLE]);
    copy_text(phone.message, sizeof(phone.message), reply[ATTR_MESSAGE]);
    phone.notif_id++;
}

static void read_reply() {
    std::vector<uint8_t> r;
    {
        std::lock_guard<std::mutex> lock(received_mutex);
        r = received;
    }
    if (waiting == WAIT_NOTIF) {
        if (r.size() < 5 || r[0] != GET_NOTIF || le32(&r[1]) != asked.uid) return;
        if (!ancs_attributes(&r[5], r.size() - 5, asked_count, reply)) return;
        waiting = IDLE;
        if (asked.call) {
            for (Call &call : calls)
                if (call.uid == asked.uid && !reply[ATTR_TITLE].empty()) call.name = reply[ATTR_TITLE];
            return publish_call();
        }
        if (app_names.count(reply[ATTR_APP]) || app_names.size() >= 24) return publish_notif();
        std::vector<uint8_t> request = {GET_APP};
        request.insert(request.end(), reply[ATTR_APP].begin(), reply[ATTR_APP].end());
        request.insert(request.end(), {0, 0});  // fin de l'identifiant, puis attribut 0 : le nom affiché
        if (ask(request)) waiting = WAIT_APP;
        else publish_notif();
    } else {
        size_t end = 1;
        while (end < r.size() && r[end]) end++;
        std::string name[4];
        if (r.empty() || r[0] != GET_APP || end >= r.size() || !ancs_attributes(&r[end] + 1, r.size() - end - 1, 1, name)) return;
        waiting = IDLE;
        if (!name[0].empty()) app_names[reply[ATTR_APP]] = name[0];
        publish_notif();
    }
}

void ancs_poll() {
    if (!control) return;
    if (answer >= 0) {
        bool accept = answer;
        answer = -1;
        if (!calls.empty()) {
            uint32_t uid = calls.back().uid;
            uint8_t request[] = {DO_ACTION, (uint8_t)uid, (uint8_t)(uid >> 8), (uint8_t)(uid >> 16), (uint8_t)(uid >> 24), (uint8_t)(accept ? 0 : 1)};
            control->writeValue(request, sizeof(request), true);
            end_call(uid);
        }
    }
    if (waiting != IDLE) {
        read_reply();
        if (waiting != IDLE && millis() - asked_at > 3000) waiting = IDLE;  // réponse perdue
    }
    // Les annonces sont lues même pendant une demande : un appel s'affiche tout de suite, son nom suit.
    Event e;
    while (xQueueReceive(events, &e, 0)) {
        if (e.id == EVENT_REMOVED) {
            for (size_t i = asks.size(); i-- > 0;)
                if (asks[i].uid == e.uid) asks.erase(asks.begin() + i);
            end_call(e.uid);  // décroché, refusé ou raccroché : un autre appel peut encore sonner
        }
        if (e.id != EVENT_ADDED || e.flags & FLAG_OLD) continue;
        if (e.category == CATEGORY_CALL) {
            if (!setting(SET_CALLS)) continue;
            calls.push_back({e.uid, "Appel entrant"});
            asks.push_front({e.uid, true});
            publish_call();
        } else if (setting(SET_NOTIFS) && !(e.flags & FLAG_SILENT) && asks.size() < 8) {
            asks.push_back({e.uid, false});
        }
    }
    if (waiting == IDLE && !asks.empty()) ask_next();
}

PhoneState phone_get() {
    std::lock_guard<std::mutex> lock(phone_mutex);
    return phone;
}

void phone_answer(bool accept) {
    answer = accept;
    std::lock_guard<std::mutex> lock(phone_mutex);
    phone.call = false;
}
