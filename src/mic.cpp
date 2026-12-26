// Micro INMP441 en I2S, écouté sur le cœur 0. Allumé seulement si l'option est choisie dans les réglages :
// une broche sans micro capterait des parasites pris pour du son.
#include <Arduino.h>
#include <driver/i2s.h>
#include <mutex>
#include "app.h"
#include "audio.h"
#include "board.h"

static AudioAnalyzer analyzer;
static volatile bool wanted = false;
static bool heard = false;
static float latest_db, latest_bands[AUDIO_BANDS];
static std::mutex sound_mutex;

static bool mic_start() {
    i2s_config_t config = {};
    config.mode = i2s_mode_t(I2S_MODE_MASTER | I2S_MODE_RX);
    config.sample_rate = AUDIO_RATE;
    config.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
    config.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
    config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    config.dma_buf_count = 4;
    config.dma_buf_len = 256;
    if (i2s_driver_install(I2S_NUM_0, &config, 0, nullptr) != ESP_OK) return false;
    i2s_pin_config_t pins = {};
    pins.mck_io_num = I2S_PIN_NO_CHANGE;
    pins.bck_io_num = BOARD_MIC_SCK;
    pins.ws_io_num = BOARD_MIC_WS;
    pins.data_out_num = I2S_PIN_NO_CHANGE;
    pins.data_in_num = BOARD_MIC_SD;
    return i2s_set_pin(I2S_NUM_0, &pins) == ESP_OK;
}

static void mic_task(void *) {
    static int32_t block[AUDIO_BLOCK];
    if (!mic_start()) {
        Serial.println("Micro : I2S indisponible");
        vTaskDelete(nullptr);
    }
    for (;;) {
        size_t got = 0;
        i2s_read(I2S_NUM_0, block, sizeof(block), &got, portMAX_DELAY);
        bool ok = wanted && got == sizeof(block) && analyzer.run(block);
        std::lock_guard<std::mutex> lock(sound_mutex);
        heard = ok;
        if (!ok) continue;
        latest_db = analyzer.db;
        memcpy(latest_bands, analyzer.bands, sizeof(latest_bands));
    }
}

void mic_enable(bool on) {
    static bool started = false;
    wanted = on;
    if (on && !started) started = xTaskCreatePinnedToCore(mic_task, "micro", 4096, nullptr, 2, nullptr, 0) == pdPASS;
}

bool mic_read(float *db, float *bands) {
    std::lock_guard<std::mutex> lock(sound_mutex);
    if (!wanted || !heard) return false;
    *db = latest_db;
    memcpy(bands, latest_bands, sizeof(latest_bands));
    return true;
}
