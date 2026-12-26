// JC3248W535 : ESP32-S3, AXS15231B 480x320 en QSPI, tactile capacitif.
#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include <driver/spi_master.h>
#include "app.h"
#include "board.h"

const int BOARD_BACKLIGHT = 1, BOARD_MIC_SCK = 15, BOARD_MIC_WS = 16, BOARD_MIC_SD = 7;  // micro : connecteur P2
static const int PIN_CS = 45, PIN_TOUCH_SDA = 4, PIN_TOUCH_SCL = 8;
static const uint8_t TOUCH_ADDR = 0x3B;

// Arduino_GFX initialise le panneau. Les images partent ensuite par DMA sur la même liaison, ce qu'il ne sait pas
// faire : on lui emprunte sa liaison SPI, privée (version figée dans platformio.ini).
static Arduino_ESP32QSPI *bus = new Arduino_ESP32QSPI(PIN_CS, 47, 21, 48, 40, 39);
static Arduino_GFX *panel = new Arduino_AXS15231B(bus, GFX_NOT_DEFINED, 0, false, 320, 480);
typedef spi_device_handle_t Arduino_ESP32QSPI::*HandleMember;
template <HandleMember member> struct Borrow {
    friend spi_device_handle_t borrow_handle(Arduino_ESP32QSPI *b) { return b->*member; }
};
template struct Borrow<&Arduino_ESP32QSPI::_handle>;
spi_device_handle_t borrow_handle(Arduino_ESP32QSPI *b);

// Ce panneau ne reçoit que des images entières, en portrait : le cœur 0 tourne l'image par tranches de 16 colonnes et
// envoie une tranche pendant qu'il prépare la suivante. Le cœur 1 dessine déjà l'image d'après.
static const int SLICE = 16, SLICE_BYTES = SLICE * UI_HEIGHT * 2;
static uint16_t *slices[2];
static const uint16_t *volatile next_frame;
static SemaphoreHandle_t frame_ready, sender_idle;
static volatile uint32_t frames = 0;

static void IRAM_ATTR rotate_slice(const uint16_t *frame, int first, uint16_t *out) {
    for (int y = 0; y < UI_HEIGHT; y++) {
        const uint16_t *in = frame + y * UI_WIDTH + first;
        uint16_t *to = out + UI_HEIGHT - 1 - y;
        for (int i = 0; i < SLICE; i++, to += UI_HEIGHT) *to = __builtin_bswap16(in[i]);
    }
}

static void send_task(void *) {
    spi_device_handle_t spi = borrow_handle(bus);
    static spi_transaction_ext_t sends[2];
    spi_transaction_t *done;
    for (;;) {
        xSemaphoreTake(frame_ready, portMAX_DELAY);
        const uint16_t *frame = next_frame;
        bus->writeCommand(0x2C);
        digitalWrite(PIN_CS, LOW);
        for (int slice = 0; slice < UI_WIDTH / SLICE; slice++) {
            int k = slice & 1;
            rotate_slice(frame, slice * SLICE, slices[k]);
            if (slice) spi_device_get_trans_result(spi, &done, portMAX_DELAY);
            sends[k] = {};
            sends[k].base.flags = SPI_TRANS_MODE_QIO;
            if (slice) sends[k].base.flags |= SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR | SPI_TRANS_VARIABLE_DUMMY;
            else {
                sends[k].base.cmd = 0x32;
                sends[k].base.addr = 0x003C00;
            }
            sends[k].base.tx_buffer = slices[k];
            sends[k].base.length = SLICE_BYTES * 8;
            ESP_ERROR_CHECK(spi_device_queue_trans(spi, &sends[k].base, portMAX_DELAY));
        }
        spi_device_get_trans_result(spi, &done, portMAX_DELAY);
        digitalWrite(PIN_CS, HIGH);
        frames++;
        xSemaphoreGive(sender_idle);
    }
}

const char *board_begin() {
    if (!psramFound()) return "PSRAM introuvable";
    if (!panel->begin(40000000)) return "Ecran introuvable";
    panel->fillScreen(0);
    Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL, 400000);

    for (auto &slice : slices)
        if (!(slice = (uint16_t *)heap_caps_aligned_alloc(16, SLICE_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL))) return "Memoire DMA insuffisante";
    frame_ready = xSemaphoreCreateBinary();
    sender_idle = xSemaphoreCreateBinary();
    xSemaphoreGive(sender_idle);
    xTaskCreatePinnedToCore(send_task, "ecran", 4096, nullptr, 5, nullptr, 0);  // passe avant le dessin (3)
    return nullptr;
}

void board_show(const uint16_t *frame) {
    xSemaphoreTake(sender_idle, portMAX_DELAY);  // l'image précédente doit être partie : LVGL va réutiliser sa place
    next_frame = frame;
    xSemaphoreGive(frame_ready);
}

uint32_t frames_shown() { return frames; }

bool board_touch(int *x, int *y) {
    static const uint8_t request[11] = {0xB5, 0xAB, 0xA5, 0x5A, 0, 0, 0, 8, 0, 0, 0};
    uint8_t d[8];
    Wire.beginTransmission(TOUCH_ADDR);
    Wire.write(request, sizeof(request));
    if (Wire.endTransmission() != 0 || Wire.requestFrom(TOUCH_ADDR, (uint8_t)sizeof(d)) != sizeof(d)) return false;
    Wire.readBytes(d, sizeof(d));

    int raw_x = (d[2] & 0x0F) << 8 | d[3], raw_y = (d[4] & 0x0F) << 8 | d[5];
    if (d[1] < 1 || d[1] > 2 || raw_x > UI_HEIGHT || raw_y > UI_WIDTH) return false;
    *x = min(raw_y, UI_WIDTH - 1);
    *y = constrain(UI_HEIGHT - raw_x, 0, UI_HEIGHT - 1);
    return true;
}
