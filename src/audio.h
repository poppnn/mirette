// Analyse du son du micro : décibels et niveaux par bande de fréquences, sans dépendance matérielle.
#pragma once
#include <math.h>
#include <stdint.h>

static const int AUDIO_BANDS = 20, AUDIO_BLOCK = 512, AUDIO_RATE = 16000;

struct AudioAnalyzer {
    float bands[AUDIO_BANDS];  // 0..1, des graves aux aigus
    float db;                  // dB SPL non pondérés
    float ceiling = -50;       // la bande la plus forte récente : les barres s'adaptent au volume
    float re[AUDIO_BLOCK], im[AUDIO_BLOCK];

    // Échantillons d'un INMP441 : 24 bits utiles en haut de mots de 32 bits. false si le micro ne donne rien.
    bool run(const int32_t *samples) {
        const int N = AUDIO_BLOCK;
        float mean = 0, square = 0;
        for (int i = 0; i < N; i++) mean += (re[i] = (samples[i] >> 8) / 8388608.0f) / N;
        for (int i = 0; i < N; i++) {
            re[i] -= mean;
            square += re[i] * re[i] / N;
        }
        if (square < 1e-13f) return false;  // sous le bruit propre du micro : fil débranché
        db = 10 * log10f(square) + 120;     // INMP441 : -26 dBFS à 94 dB

        for (int i = 0; i < N; i++) {
            re[i] *= (0.5f - 0.5f * cosf(2 * (float)M_PI * i / N)) * 4 / N;
            im[i] = 0;
        }
        fft();

        float levels[AUDIO_BANDS], loudest = -200;
        for (int b = 0; b < AUDIO_BANDS; b++) {  // 50 Hz à 7,5 kHz, largeurs égales à l'oreille
            int from = (int)(50 * powf(150, b / (float)AUDIO_BANDS) * N / AUDIO_RATE);
            int to = (int)(50 * powf(150, (b + 1) / (float)AUDIO_BANDS) * N / AUDIO_RATE);
            float power = 1e-20f;
            for (int k = from; k < to || k == from; k++) power = fmaxf(power, re[k] * re[k] + im[k] * im[k]);
            levels[b] = 10 * log10f(power) + b * 0.9f;  // la musique a moins d'énergie dans les aigus
            loudest = fmaxf(loudest, levels[b]);
        }
        ceiling = fmaxf(fmaxf(ceiling - 0.15f, loudest), -55);
        for (int b = 0; b < AUDIO_BANDS; b++) bands[b] = fminf(1, fmaxf(0, 1 + (levels[b] - ceiling) / 36));
        return true;
    }

    void fft() {
        const int N = AUDIO_BLOCK;
        for (int i = 1, j = 0; i < N; i++) {
            int bit = N >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) {
                float t = re[i];
                re[i] = re[j];
                re[j] = t;
            }
        }
        for (int size = 2; size <= N; size *= 2)
            for (int k = 0; k < size / 2; k++) {
                float angle = -2 * (float)M_PI * k / size, wr = cosf(angle), wi = sinf(angle);
                for (int a = k; a < N; a += size) {
                    int b = a + size / 2;
                    float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - tr;
                    im[b] = im[a] - ti;
                    re[a] += tr;
                    im[a] += ti;
                }
            }
    }
};
