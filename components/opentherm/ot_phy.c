// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ot_phy.h"
#include "driver/rmt_tx.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "ot_phy";

// Een edge halverwege een bit ligt 1000 µs na de vorige; een flank op de
// bitgrens ligt er 500 µs na. 750 µs scheidt de twee betrouwbaar.
#define MID_BIT_THRESHOLD_US 750

// Maximale gap tussen twee midden-bit-flanken is 1000 µs. Zien we 3 ms niets,
// dan is het frame afgelopen of afgebroken.
#define FRAME_IDLE_TIMEOUT_MS 3

#define EDGE_QUEUE_LEN  160   // ruim 2 frames aan flanken
#define FRAME_QUEUE_LEN 4

typedef struct {
    int64_t ts_us;
    uint8_t level;
} edge_event_t;

typedef enum {
    RX_IDLE = 0,
    RX_START_BIT,
    RX_RECEIVING,
} rx_state_t;

struct ot_phy_s {
    ot_phy_config_t  cfg;
    volatile bool    invert_in;    // runtime aanpasbaar (zelftest)
    volatile bool    rx_muted;     // tijdens eigen transmissie

    rmt_channel_handle_t tx_chan;
    rmt_encoder_handle_t tx_encoder;

    QueueHandle_t edge_queue;
    QueueHandle_t frame_queue;
    TaskHandle_t  decoder_task;

    ot_phy_stats_t stats;
};

static bool s_isr_service_installed = false;

// ── Ontvangst: interrupt ─────────────────────────────────────────────────────

// Doet bewust zo min mogelijk: timestamp + niveau in de queue, klaar.
static void IRAM_ATTR ot_phy_isr(void *arg)
{
    struct ot_phy_s *phy = (struct ot_phy_s *)arg;
    if (phy->rx_muted) return;

    edge_event_t ev = {
        .ts_us = esp_timer_get_time(),
        .level = (uint8_t)gpio_get_level(phy->cfg.in_gpio),
    };

    BaseType_t higher_woken = pdFALSE;
    xQueueSendFromISR(phy->edge_queue, &ev, &higher_woken);
    if (higher_woken == pdTRUE) portYIELD_FROM_ISR();
}

// ── Ontvangst: Manchester-decoder ────────────────────────────────────────────

static void ot_phy_decoder_task(void *arg)
{
    struct ot_phy_s *phy = (struct ot_phy_s *)arg;

    rx_state_t state     = RX_IDLE;
    int64_t    t_ref     = 0;
    uint32_t   frame     = 0;
    int        bit_index = 0;

    while (1) {
        edge_event_t ev;
        if (xQueueReceive(phy->edge_queue, &ev, pdMS_TO_TICKS(FRAME_IDLE_TIMEOUT_MS)) != pdTRUE) {
            // Stilte op de lijn: een half ontvangen frame is verloren.
            if (state != RX_IDLE) {
                if (state == RX_RECEIVING && bit_index > 0) {
                    phy->stats.framing_errors++;
                    ESP_LOGD(TAG, "[%s] frame afgebroken na %d bits", phy->cfg.name, bit_index);
                }
                state = RX_IDLE;
            }
            continue;
        }

        int level = ev.level ^ (phy->invert_in ? 1 : 0);

        switch (state) {
        case RX_IDLE:
            // Het startbit begint met een flank naar actief.
            if (level == 1) {
                state = RX_START_BIT;
                t_ref = ev.ts_us;
            }
            break;

        case RX_START_BIT:
            // Midden in het startbit klapt de lijn terug binnen 750 µs.
            if ((ev.ts_us - t_ref) < MID_BIT_THRESHOLD_US && level == 0) {
                state     = RX_RECEIVING;
                t_ref     = ev.ts_us;
                frame     = 0;
                bit_index = 0;
            } else {
                phy->stats.framing_errors++;
                state = RX_IDLE;
            }
            break;

        case RX_RECEIVING:
            // Alleen midden-bit-flanken tellen; grensflanken liggen te dichtbij.
            if ((ev.ts_us - t_ref) <= MID_BIT_THRESHOLD_US) break;

            if (bit_index < 32) {
                frame = (frame << 1) | (uint32_t)(!level);
                t_ref = ev.ts_us;
                bit_index++;
            } else {
                // Stopbit — frame compleet.
                phy->stats.frames_rx++;
                if (xQueueSend(phy->frame_queue, &frame, 0) != pdTRUE) {
                    phy->stats.overruns++;
                    ESP_LOGW(TAG, "[%s] frame-queue vol, frame weggegooid", phy->cfg.name);
                }
                state = RX_IDLE;
            }
            break;
        }
    }
}

// ── Verzenden: RMT ───────────────────────────────────────────────────────────

// Eén Manchester-bit past precies in één RMT-symbool (twee helften van 500 µs).
// bit 1 = LAAG dan HOOG, bit 0 = HOOG dan LAAG (zie ot_phy.h).
static inline rmt_symbol_word_t manchester_symbol(bool bit)
{
    rmt_symbol_word_t sym = {
        .level0    = bit ? 0 : 1,
        .duration0 = OT_HALF_BIT_US,
        .level1    = bit ? 1 : 0,
        .duration1 = OT_HALF_BIT_US,
    };
    return sym;
}

esp_err_t ot_phy_send(ot_phy_handle_t phy, uint32_t raw)
{
    if (!phy) return ESP_ERR_INVALID_ARG;

    rmt_symbol_word_t symbols[OT_FRAME_BITS];
    symbols[0] = manchester_symbol(true);                 // startbit
    for (int i = 0; i < 32; i++) {
        symbols[1 + i] = manchester_symbol((raw >> (31 - i)) & 1);  // MSB eerst
    }
    symbols[33] = manchester_symbol(true);                // stopbit

    // Onze eigen transmissie mag de ontvanger van deze poort niet triggeren.
    phy->rx_muted = true;

    const rmt_transmit_config_t tx_conf = {
        .loop_count = 0,
        .flags = { .eot_level = 1 },   // idle = HOOG
    };

    esp_err_t err = rmt_transmit(phy->tx_chan, phy->tx_encoder, symbols, sizeof(symbols), &tx_conf);
    if (err == ESP_OK) {
        err = rmt_tx_wait_all_done(phy->tx_chan, pdMS_TO_TICKS(200));
    }

    // Flanken die tijdens de mute zijn ontstaan verwijderen voordat we weer luisteren.
    xQueueReset(phy->edge_queue);
    phy->rx_muted = false;

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "[%s] versturen mislukt: %s", phy->cfg.name, esp_err_to_name(err));
        return err;
    }

    phy->stats.frames_tx++;
    return ESP_OK;
}

// ── Publieke API ─────────────────────────────────────────────────────────────

esp_err_t ot_phy_recv(ot_phy_handle_t phy, uint32_t *out_raw, uint32_t timeout_ms)
{
    if (!phy || !out_raw) return ESP_ERR_INVALID_ARG;
    TickType_t ticks = (timeout_ms == portMAX_DELAY) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xQueueReceive(phy->frame_queue, out_raw, ticks) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
}

void ot_phy_flush(ot_phy_handle_t phy)
{
    if (!phy) return;
    xQueueReset(phy->frame_queue);
}

void ot_phy_set_invert_in(ot_phy_handle_t phy, bool invert)
{
    if (!phy) return;
    phy->invert_in = invert;
    xQueueReset(phy->edge_queue);
}

bool ot_phy_get_invert_in(ot_phy_handle_t phy)
{
    return phy ? phy->invert_in : false;
}

void ot_phy_get_stats(ot_phy_handle_t phy, ot_phy_stats_t *out)
{
    if (!phy || !out) return;
    *out = phy->stats;
}

esp_err_t ot_phy_new(const ot_phy_config_t *cfg, ot_phy_handle_t *out_phy)
{
    if (!cfg || !out_phy) return ESP_ERR_INVALID_ARG;

    struct ot_phy_s *phy = calloc(1, sizeof(struct ot_phy_s));
    if (!phy) return ESP_ERR_NO_MEM;

    phy->cfg       = *cfg;
    phy->invert_in = cfg->invert_in;

    phy->edge_queue  = xQueueCreate(EDGE_QUEUE_LEN, sizeof(edge_event_t));
    phy->frame_queue = xQueueCreate(FRAME_QUEUE_LEN, sizeof(uint32_t));
    if (!phy->edge_queue || !phy->frame_queue) {
        ESP_LOGE(TAG, "[%s] queues aanmaken mislukt", cfg->name);
        goto fail;
    }

    // ── Zender ──
    rmt_tx_channel_config_t tx_cfg = {
        .gpio_num          = cfg->out_gpio,
        .clk_src           = RMT_CLK_SRC_DEFAULT,
        .resolution_hz     = 1000000,   // 1 tick = 1 µs
        .mem_block_symbols = 64,
        .trans_queue_depth = 4,
        .flags = { .invert_out = cfg->invert_out },
    };
    esp_err_t err = rmt_new_tx_channel(&tx_cfg, &phy->tx_chan);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "[%s] RMT-kanaal aanmaken mislukt: %s", cfg->name, esp_err_to_name(err));
        goto fail;
    }

    rmt_copy_encoder_config_t enc_cfg = {};
    err = rmt_new_copy_encoder(&enc_cfg, &phy->tx_encoder);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "[%s] RMT-encoder aanmaken mislukt: %s", cfg->name, esp_err_to_name(err));
        goto fail;
    }

    err = rmt_enable(phy->tx_chan);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "[%s] RMT inschakelen mislukt: %s", cfg->name, esp_err_to_name(err));
        goto fail;
    }

    // ── Ontvanger ──
    gpio_config_t in_cfg = {
        .pin_bit_mask = 1ULL << cfg->in_gpio,
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_ANYEDGE,
    };
    err = gpio_config(&in_cfg);
    if (err != ESP_OK) goto fail;

    if (!s_isr_service_installed) {
        // IRAM: de ISR moet blijven draaien terwijl de flash-cache uit staat
        // (NVS-commit, OTA-write), anders missen we frames.
        err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) goto fail;
        s_isr_service_installed = true;
    }

    err = gpio_isr_handler_add(cfg->in_gpio, ot_phy_isr, phy);
    if (err != ESP_OK) goto fail;

    char task_name[16];
    snprintf(task_name, sizeof(task_name), "ot_rx_%s", cfg->name);
    if (xTaskCreate(ot_phy_decoder_task, task_name, 3072, phy, 11, &phy->decoder_task) != pdPASS) {
        ESP_LOGE(TAG, "[%s] decoder-taak starten mislukt", cfg->name);
        goto fail;
    }

    ESP_LOGI(TAG, "[%s] klaar — in=GPIO%d (inv=%d), out=GPIO%d (inv=%d)",
             cfg->name, cfg->in_gpio, cfg->invert_in, cfg->out_gpio, cfg->invert_out);

    *out_phy = phy;
    return ESP_OK;

fail:
    if (phy->tx_chan)     { rmt_disable(phy->tx_chan); rmt_del_channel(phy->tx_chan); }
    if (phy->tx_encoder)  rmt_del_encoder(phy->tx_encoder);
    if (phy->edge_queue)  vQueueDelete(phy->edge_queue);
    if (phy->frame_queue) vQueueDelete(phy->frame_queue);
    free(phy);
    return ESP_FAIL;
}
