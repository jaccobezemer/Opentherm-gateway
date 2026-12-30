// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ot_gateway.h"
#include "ot_log.h"
#include "ot_proto.h"
#include "ot_state.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "ot_gw";

static ot_phy_handle_t    s_master;   // richting ketel
static ot_phy_handle_t    s_slave;    // richting thermostaat
static ot_gateway_stats_t s_stats;
static volatile bool      s_verbose;

// Pauze-vlag voor de loopback-zelftest; de gateway-taak polt hem.
static volatile bool s_paused;
static volatile bool s_task_idle;

// Hoe lang de hoofdlus blokkeert op een verzoek van de thermostaat. Kort genoeg
// om de pauze-vlag snel op te merken, lang genoeg om niet te draaien voor niets.
#define REQUEST_POLL_MS 500

// ── Framebehandeling ─────────────────────────────────────────────────────────

// Logt, decodeert en meldt een frame. Geeft false als het frame niet
// doorgestuurd mag worden.
static bool handle_frame(char dir, uint32_t raw)
{
    ot_frame_t f;
    bool ok = (ot_frame_parse(raw, &f) == ESP_OK);

    ot_log_add(dir, raw, ok);

    if (!ok) {
        s_stats.parity_errors++;
        // Bewust niet doorsturen: een frame dat wij fout gelezen hebben, mogen
        // we niet als "waarheid" aan de andere kant afleveren. De thermostaat
        // herhaalt zijn verzoek binnen een seconde.
        ESP_LOGW(TAG, "%c%08" PRIX32 " pariteitsfout — niet doorgestuurd", dir, raw);
        return false;
    }

    ot_state_update(&f);

    if (s_verbose) {
        char val[64];
        ot_format_value(&f, val, sizeof(val));
        ESP_LOGI(TAG, "%c%08" PRIX32 "  %-14s %-28s %s",
                 dir, raw, ot_msg_type_name(f.type), ot_msg_name(f.id), val);
    }

    return true;
}

// ── Pass-through lus ─────────────────────────────────────────────────────────

static void ot_gateway_task(void *arg)
{
    ESP_LOGI(TAG, "Gateway actief — monitor mode, frames worden ongewijzigd doorgegeven");

    while (1) {
        if (s_paused) {
            s_task_idle = true;
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        s_task_idle = false;

        // 1. Verzoek van de thermostaat.
        uint32_t request;
        if (ot_phy_recv(s_slave, &request, REQUEST_POLL_MS) != ESP_OK) continue;
        if (!handle_frame('T', request)) continue;
        s_stats.requests++;

        // 2. Ongewijzigd doorsturen naar de ketel.
        //    (Een latere override-laag hoort hier: request = filter(request).)
        ot_phy_flush(s_master);   // eventuele oude antwoorden weg
        if (ot_phy_send(s_master, request) != ESP_OK) continue;

        // 3. Antwoord van de ketel afwachten.
        uint32_t response;
        if (ot_phy_recv(s_master, &response, OT_RESPONSE_TIMEOUT_MS) != ESP_OK) {
            s_stats.response_timeouts++;
            // Niets terugsturen: de thermostaat handelt zijn eigen timeout af.
            continue;
        }
        if (!handle_frame('B', response)) continue;
        s_stats.responses++;

        // 4. Ongewijzigd terug naar de thermostaat.
        ot_phy_send(s_slave, response);
    }
}

// ── Publieke API ─────────────────────────────────────────────────────────────

esp_err_t ot_gateway_init(const ot_gateway_config_t *cfg)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;

    ot_phy_config_t master_cfg = {
        .in_gpio    = cfg->master_in,
        .out_gpio   = cfg->master_out,
        .invert_in  = cfg->invert_master_in,
        .invert_out = cfg->invert_master_out,
        .name       = "master",
    };
    esp_err_t err = ot_phy_new(&master_cfg, &s_master);
    if (err != ESP_OK) return err;

    ot_phy_config_t slave_cfg = {
        .in_gpio    = cfg->slave_in,
        .out_gpio   = cfg->slave_out,
        .invert_in  = cfg->invert_slave_in,
        .invert_out = cfg->invert_slave_out,
        .name       = "slave",
    };
    return ot_phy_new(&slave_cfg, &s_slave);
}

void ot_gateway_set_verbose(bool enabled)
{
    s_verbose = enabled;
}

esp_err_t ot_gateway_start(void)
{
    if (!s_master || !s_slave) return ESP_ERR_INVALID_STATE;

    // Prioriteit 10: boven de webserver en WiFi, want de thermostaat verwacht
    // binnen 800 ms een antwoord.
    if (xTaskCreate(ot_gateway_task, "ot_gw", 4096, NULL, 10, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Gateway-taak starten mislukt");
        return ESP_FAIL;
    }
    return ESP_OK;
}

void ot_gateway_get_stats(ot_gateway_stats_t *out)
{
    if (out) *out = s_stats;
}

void ot_gateway_get_phy_stats(ot_phy_stats_t *out_master, ot_phy_stats_t *out_slave)
{
    if (out_master) ot_phy_get_stats(s_master, out_master);
    if (out_slave)  ot_phy_get_stats(s_slave,  out_slave);
}

void ot_gateway_log_stats(void)
{
    ot_phy_stats_t m, s;
    ot_gateway_get_phy_stats(&m, &s);

    ESP_LOGI(TAG, "verzoeken=%" PRIu32 " antwoorden=%" PRIu32 " timeouts=%" PRIu32
                  " pariteitsfouten=%" PRIu32
                  " | master rx=%" PRIu32 "/framing=%" PRIu32
                  " | slave rx=%" PRIu32 "/framing=%" PRIu32,
             s_stats.requests, s_stats.responses, s_stats.response_timeouts,
             s_stats.parity_errors,
             m.frames_rx, m.framing_errors, s.frames_rx, s.framing_errors);
}

esp_err_t ot_gateway_selftest(int count, int *out_ok, char *msg, size_t msglen)
{
    if (!s_master || !s_slave) return ESP_ERR_INVALID_STATE;
    if (count < 1)  count = 8;
    if (count > 64) count = 64;

    // Gateway-taak stilzetten zodat die de testframes niet opeet.
    s_paused = true;
    for (int i = 0; i < 60 && !s_task_idle; i++) vTaskDelay(pdMS_TO_TICKS(20));

    // Een direct draadje mist de inversie die de echte bus wél heeft.
    bool saved_invert = ot_phy_get_invert_in(s_slave);
    ot_phy_set_invert_in(s_slave, !saved_invert);
    ot_phy_flush(s_slave);

    int ok = 0;
    uint32_t last_sent = 0, last_got = 0;
    for (int i = 0; i < count; i++) {
        last_sent = ot_frame_build(OT_MSG_READ_DATA, (uint8_t)(i & 0x7F),
                                   (uint16_t)(0xA500 + i));
        if (ot_phy_send(s_master, last_sent) != ESP_OK) continue;

        last_got = 0;
        if (ot_phy_recv(s_slave, &last_got, 100) == ESP_OK && last_got == last_sent) ok++;
    }

    ot_phy_set_invert_in(s_slave, saved_invert);
    ot_phy_flush(s_slave);
    s_paused = false;

    if (out_ok) *out_ok = ok;
    if (msg && msglen) {
        if (ok == count) {
            snprintf(msg, msglen, "%d/%d frames bit-identiek terugontvangen.", ok, count);
        } else {
            snprintf(msg, msglen,
                     "%d/%d geslaagd. Laatst verstuurd 0x%08" PRIX32 ", ontvangen 0x%08" PRIX32
                     ". Controleer de draadbrug OT_MASTER_OUT -> OT_SLAVE_IN en de inversie-instellingen.",
                     ok, count, last_sent, last_got);
        }
    }

    ESP_LOGI(TAG, "Zelftest: %d/%d geslaagd", ok, count);
    return ok == count ? ESP_OK : ESP_FAIL;
}
