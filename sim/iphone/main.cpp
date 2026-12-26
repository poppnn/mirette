// Rejoue les échanges d'un iPhone (annonce, question, réponse) avec le vrai src/ancs.cpp.
#undef NDEBUG
#include <assert.h>
#include "../../src/ancs.h"
#include "../../src/app.h"

int pref_get(const char *, int fallback) { return fallback; }
void pref_set(const char *, int) {}

static NimBLEClient iphone;
enum { ADDED = 0, REMOVED = 2, CALL = 1, SOCIAL = 4 };

static void announce(uint8_t event, uint8_t category, uint8_t uid) {
    uint8_t e[8] = {event, 0, category, 1, uid, 0, 0, 0};
    iphone.service.source.notify(nullptr, e, 8, true);
    ancs_poll();
}

static void answer_title(uint8_t uid, const char *title) {
    std::vector<uint8_t> r = {0, uid, 0, 0, 0, 0, 3, 0, 'a', '.', 'b', 1, (uint8_t)strlen(title), 0};
    r.insert(r.end(), title, title + strlen(title));
    iphone.service.data.notify(nullptr, r.data(), r.size(), true);
    ancs_poll();
}

static void answer_app() {
    uint8_t r[] = {1, 'a', '.', 'b', 0, 0, 1, 0, 'B'};
    iphone.service.data.notify(nullptr, r, sizeof(r), true);
    ancs_poll();
}

static void expect_notif(uint32_t id, const char *title) {
    PhoneState p = phone_get();
    assert(p.notif_id == id && !strcmp(p.title, title) && !strcmp(p.app, "B") && !p.call);
}

int main() {
    settings_load();
    assert(ancs_subscribe(&iphone));

    announce(ADDED, SOCIAL, 0);  // le numéro 0 est une notification comme une autre
    answer_title(0, "Camille");
    answer_app();
    expect_notif(1, "Camille");

    announce(ADDED, CALL, 5);
    assert(phone_get().call && !strcmp(phone_get().caller, "Appel entrant"));
    answer_title(5, "Zoé");
    assert(!strcmp(phone_get().caller, "Zoé"));
    phone_answer(true);
    ancs_poll();
    const std::vector<uint8_t> accept = {2, 5, 0, 0, 0, 0};
    assert(iphone.service.control.written == accept && !phone_get().call);

    ancs_reset();  // reconnexion : l'iPhone reprend les mêmes numéros
    assert(ancs_subscribe(&iphone));
    announce(ADDED, SOCIAL, 5);
    answer_title(5, "Après");
    expect_notif(2, "Après");

    announce(ADDED, SOCIAL, 7);  // réponse perdue...
    announce(ADDED, SOCIAL, 8);
    announce(ADDED, CALL, 9);
    assert(phone_get().call);    // ...l'appel s'affiche quand même tout de suite
    fake_ms += 3100;
    ancs_poll();
    answer_title(9, "Papa");     // et son nom passe avant la notification en attente
    assert(!strcmp(phone_get().caller, "Papa"));
    announce(REMOVED, CALL, 9);
    assert(!phone_get().call);
    answer_title(8, "Ensuite");
    expect_notif(3, "Ensuite");

    announce(ADDED, SOCIAL, 10);
    announce(ADDED, SOCIAL, 11);
    announce(REMOVED, SOCIAL, 11);  // lue sur l'iPhone avant qu'on demande son texte
    answer_title(10, "Dix");
    expect_notif(4, "Dix");
    iphone.service.control.written.clear();
    ancs_poll();
    assert(iphone.service.control.written.empty());

    // Un deuxième appel qui raccroche rend la place au premier.
    answer_title(10, "Dix");
    announce(ADDED, CALL, 20);
    answer_title(20, "Papa");
    announce(ADDED, CALL, 21);
    answer_title(21, "Pub");
    assert(!strcmp(phone_get().caller, "Pub"));
    announce(REMOVED, CALL, 21);
    assert(phone_get().call && !strcmp(phone_get().caller, "Papa"));
    announce(ADDED, CALL, 22);
    phone_answer(false);  // refuser vise l'appel affiché, le 22
    ancs_poll();
    const std::vector<uint8_t> refuse = {2, 22, 0, 0, 0, 1};
    assert(iphone.service.control.written == refuse);
    assert(phone_get().call && !strcmp(phone_get().caller, "Papa"));
    announce(REMOVED, CALL, 20);
    assert(!phone_get().call);

    puts("OK");
    return 0;
}
