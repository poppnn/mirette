// Session Wi-Fi, après un redémarrage sans Bluetooth : page web de réglages, ou mise à jour depuis GitHub Pages.
// Tout tourne dans une tâche, l'écran affiche net_status(). On en sort toujours par un redémarrage.
#include <Arduino.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiUdp.h>
#include <esp_ota_ops.h>
#include <mutex>
#include "app.h"
#include "dns.h"
#include "net.h"
#include "ota_roots.h"
#include "webui.h"

#define OTA_HOST "poppnn.github.io"
#define OTA_BASE "https://" OTA_HOST "/mirette/"
static const uint32_t READ_TIMEOUT_MS = 15000, WEB_IDLE_MS = 10 * 60 * 1000;

static NetStatus status = {};
static std::mutex status_mutex;
static Preferences wifi_prefs;

static void show(const char *title, const String &line, const String &detail = "", float progress = -1, const String &qr = "") {
    std::lock_guard<std::mutex> lock(status_mutex);
    snprintf(status.title, sizeof(status.title), "%s", title);
    snprintf(status.line, sizeof(status.line), "%s", line.c_str());
    snprintf(status.detail, sizeof(status.detail), "%s", detail.c_str());
    snprintf(status.qr, sizeof(status.qr), "%s", qr.c_str());
    status.progress = progress;
    if (progress < 0) Serial.printf("%s : %s %s\n", title, line.c_str(), detail.c_str());
}

NetStatus net_status() {
    std::lock_guard<std::mutex> lock(status_mutex);
    return status;
}

void net_restart(NetMode mode) {
    pref_set("session", mode);
    ESP.restart();
}

// ---------- Page web ----------

static void answer_dns(WiFiUDP &dns) {
    static uint8_t query[DNS_MAX], reply[DNS_MAX];
    const uint8_t ip[4] = {192, 168, 4, 1};
    if (!dns.parsePacket()) return;
    int size = dns.read(query, sizeof(query));
    size_t n = size > 0 ? dns_reply(query, size, ip, reply) : 0;
    if (!n) return;
    dns.beginPacket(dns.remoteIP(), dns.remotePort());
    dns.write(reply, n);
    dns.endPacket();
}

static void web_task(void *) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_AP);
    // Mot de passe tiré au sort à chaque session, montré seulement sur l'écran. Après l'allumage de la radio, qui
    // rend le hasard de la puce fiable.
    char password[9];
    snprintf(password, sizeof(password), "%08u", (unsigned)(esp_random() % 100000000));
    if (!WiFi.softAP("Mirette", password, 1, 0, 2)) {
        show("Erreur", "Le Wi-Fi n'a pas démarré");
        vTaskDelete(nullptr);
    }
    static WebServer server(80);
    static WiFiUDP dns;
    static uint32_t last_request;
    dns.begin(53);

    server.on("/", HTTP_GET, [] {
        last_request = millis();
        server.send_P(200, "text/html; charset=utf-8", WEBUI_PAGE);
    });
    server.on("/config", HTTP_GET, [] {
        last_request = millis();
        server.send(200, "application/json", config_json(wifi_prefs.getString("nom").c_str()).c_str());
    });
    server.on("/config", HTTP_POST, [] {
        last_request = millis();
        int chosen[SETTING_COUNT];
        for (int i = 0; i < SETTING_COUNT; i++) chosen[i] = setting((SettingId)i);
        for (int i = 0; i < server.args(); i++)
            for (int s = 0; s < SETTING_COUNT; s++)
                if (server.argName(i) == SETTINGS[s].key && !config_number(server.arg(i).c_str(), (SettingId)s, &chosen[s]))
                    return server.send(400, "text/plain; charset=utf-8", String("Valeur refusée : ") + SETTINGS[s].label);
        String name = server.arg("wifi"), pass = server.arg("motdepasse");
        if (name.length() > 32 || pass.length() > 63 || (pass.length() && pass.length() < 8))
            return server.send(400, "text/plain; charset=utf-8", "Le mot de passe Wi-Fi fait de 8 à 63 caractères");
        // Tout est vérifié : on enregistre. Un mot de passe vide garde l'ancien si le réseau n'a pas changé.
        for (int s = 0; s < SETTING_COUNT; s++)
            if (chosen[s] != setting((SettingId)s)) setting_set((SettingId)s, chosen[s]);
        if (server.hasArg("wifi")) {
            if (pass.length() || name != wifi_prefs.getString("nom")) wifi_prefs.putString("cle", pass);
            wifi_prefs.putString("nom", name);
        }
        server.send(200, "text/plain; charset=utf-8", "Enregistré");
    });
    server.on("/quitter", HTTP_POST, [] {
        server.send(200, "text/plain", "ok");
        delay(300);
        net_restart(NET_NONE);
    });
    server.on("/maj", HTTP_POST, [] {
        server.send(200, "text/plain", "ok");
        delay(300);
        net_restart(NET_UPDATE);
    });
    // Le téléphone teste internet avec une adresse à lui : renvoyé ici, il comprend qu'il y a une page à ouvrir.
    server.onNotFound([] {
        server.sendHeader("Cache-Control", "no-store");
        server.sendHeader("Location", "http://192.168.4.1/");
        server.send(302, "text/plain", "");
    });
    server.begin();
    last_request = millis();
    for (int shown = -1;; delay(2)) {
        int joined = WiFi.softAPgetStationNum() > 0;
        if (joined != shown) {  // le QR code suit : d'abord le Wi-Fi, puis la page si elle ne s'est pas ouverte
            shown = joined;
            if (joined) show("Page de réglages", "Connecté", "La page s'ouvre toute seule.\nSinon, scanne ce code.", -1, "http://192.168.4.1/");
            else show("Page de réglages", "Wi-Fi Mirette", String("Mot de passe ") + password + "\nScanne pour te connecter", -1, String("WIFI:T:WPA;S:Mirette;P:") + password + ";;");
        }
        answer_dns(dns);
        server.handleClient();
        if (millis() - last_request > WEB_IDLE_MS) net_restart(NET_NONE);
    }
}

// ---------- Mise à jour ----------

static volatile int wifi_reason = 0;

static String connect_hotspot() {
    String name = wifi_prefs.getString("nom"), pass = wifi_prefs.getString("cle");
    if (!name.length()) return "Donne d'abord ton partage de connexion dans la page web";
    WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) { wifi_reason = info.wifi_sta_disconnected.reason; }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    for (int attempt = 0; attempt < 5; attempt++) {  // l'iPhone met parfois quelques secondes à apparaître
        show("Mise à jour", "Connexion à " + name, "Ouvre l'écran Partage de connexion de l'iPhone");
        WiFi.disconnect();
        WiFi.begin(name.c_str(), pass.c_str());
        for (uint32_t start = millis(); millis() - start < 8000; delay(100))
            if (WiFi.status() == WL_CONNECTED) return "";
    }
    bool wrong = wifi_reason == 2 || wifi_reason == 15 || wifi_reason == 202 || wifi_reason == 204;
    return wrong ? "Mot de passe du partage refusé" : "Partage de connexion introuvable. Active « Maximiser la compatibilité »";
}

static String http_error(int code, WiFiClientSecure &client) {
    if (code >= 0) return "Réponse " + String(code) + " du serveur";
    char tls[80] = "";
    client.lastError(tls, sizeof(tls));
    return HTTPClient::errorToString(code) + " " + tls + ", mémoire libre " + ESP.getMaxAllocHeap() / 1024 + " Ko";
}

static String latest_version(String *version) {
    IPAddress ip;
    uint32_t start = millis();
    while (WiFi.hostByName(OTA_HOST, ip) != 1) {
        if (millis() - start > 20000) return "Pas d'internet : données mobiles activées ?";
        delay(1000);
    }
    String error;
    for (int attempt = 0; attempt < 3; attempt++, delay(2000)) {
        WiFiClientSecure client;
        HTTPClient http;
        client.setCACert(OTA_ROOTS);
        http.setTimeout(READ_TIMEOUT_MS);
        http.setReuse(false);
        http.begin(client, OTA_BASE "version.txt");
        int code = http.GET();
        if (code == HTTP_CODE_OK) {
            *version = http.getString();
            version->trim();
            return version->length() && version->length() < 24 ? "" : "Version illisible";
        }
        error = http_error(code, client);
    }
    return error;
}

static String install(const String &version) {
    // Place réservée avant la connexion chiffrée, qui prend presque toute la mémoire
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) return String("Mémoire : ") + Update.errorString();
    WiFiClientSecure client;
    HTTPClient http;
    client.setCACert(OTA_ROOTS);
    http.setTimeout(READ_TIMEOUT_MS);
    http.setReuse(false);
    http.begin(client, String(OTA_BASE "firmware.bin?v=") + version);
    int code = http.GET(), size = http.getSize();
    if (code != HTTP_CODE_OK || size <= 0) {
        Update.abort();
        return http_error(code, client);
    }
    WiFiClient *stream = http.getStreamPtr();
    static uint8_t buffer[4096];
    int got = 0;
    for (uint32_t last = millis(); got < size;) {
        size_t available = stream->available();
        if (!available) {
            if (millis() - last > READ_TIMEOUT_MS) {
                Update.abort();
                return "Téléchargement coupé, réessaie";
            }
            delay(2);
            continue;
        }
        int n = stream->readBytes(buffer, min(available, sizeof(buffer)));
        if (n <= 0 || Update.write(buffer, n) != (size_t)n) {
            Update.abort();
            return String("Écriture : ") + Update.errorString();
        }
        got += n;
        last = millis();
        show("Téléchargement", "Version " + version, "Ne coupe pas l'alimentation", got / (float)size);
    }
    // L'empreinte de l'image est vérifiée ici : un fichier abîmé n'est jamais démarré.
    return Update.end(true) ? "" : String("Image refusée : ") + Update.errorString();
}

static void update_task(void *) {
    String version, error = connect_hotspot();
    if (!error.length()) {
        show("Mise à jour", "Recherche de la dernière version");
        error = latest_version(&version);
    }
    if (!error.length() && version == FW_VERSION) {
        show("À jour", "Version " + version, "Rien à installer");
    } else {
        if (!error.length()) error = install(version);
        if (error.length()) show("Échec", "La version actuelle est gardée", error);
        else {
            show("Terminé", "Version " + version, "Après le redémarrage, confirme-la sur l'écran");
            delay(5000);
            net_restart(NET_NONE);
        }
    }
    vTaskDelete(nullptr);
}

void net_begin(NetMode mode) {
    wifi_prefs.begin("wifi");
    show(mode == NET_WEB ? "Page de réglages" : "Mise à jour", "Démarrage du Wi-Fi");
    xTaskCreatePinnedToCore(mode == NET_WEB ? web_task : update_task, "net", 12288, nullptr, 1, nullptr, 0);
}
