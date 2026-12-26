// Réponse DNS de la page de réglages : tout nom mène à l'écran, ce qui fait s'ouvrir la page toute seule.
// La bibliothèque DNSServer répond une adresse IPv4 même aux questions IPv6 et HTTPS, et une erreur aux questions
// avec option (EDNS) : les téléphones récents en posent.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static const size_t DNS_MAX = 512;

// Écrit la réponse dans out (DNS_MAX octets) et renvoie sa taille, 0 si la question est illisible.
inline size_t dns_reply(const uint8_t *query, size_t size, const uint8_t ip[4], uint8_t *out) {
    if (size < 17 || size > DNS_MAX || query[2] & 0xF8 || query[4] || query[5] != 1) return 0;  // une question simple
    size_t end = 12;
    while (end < size && query[end]) {
        if (query[end] > 63) return 0;
        end += query[end] + 1;
    }
    end += 5;  // zéro final, type et classe
    if (end > size || end + 16 > DNS_MAX) return 0;
    bool ipv4 = query[end - 4] == 0 && query[end - 3] == 1;
    memcpy(out, query, end);
    out[2] = 0x84 | (query[2] & 1);  // réponse, qui fait autorité
    out[3] = 0x80;                   // pas d'erreur
    out[6] = 0;
    out[7] = ipv4;                   // une adresse, ou « rien de ce type »
    memset(out + 8, 0, 4);
    if (!ipv4) return end;
    const uint8_t answer[12] = {0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 10, 0, 4};  // même nom, IPv4, valable 10 s
    memcpy(out + end, answer, 12);
    memcpy(out + end + 12, ip, 4);
    return end + 16;
}
