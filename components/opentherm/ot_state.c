// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ot_state.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <string.h>

typedef struct {
    uint16_t data;
    uint32_t last_ms;
    bool     valid;
} value_slot_t;

static value_slot_t      s_values[256];
static uint16_t          s_status_flags;   // HB uit verzoek, LB uit antwoord
static SemaphoreHandle_t s_mutex;

static inline uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

void ot_state_init(void)
{
    if (s_mutex) return;
    memset(s_values, 0, sizeof(s_values));
    s_status_flags = 0;
    s_mutex = xSemaphoreCreateMutex();
}

void ot_state_update(const ot_frame_t *f)
{
    if (!f || !s_mutex) return;

    // Alleen frames die een geldige waarde dragen.
    bool carries_value = (f->type == OT_MSG_READ_ACK ||
                          f->type == OT_MSG_WRITE_ACK ||
                          f->type == OT_MSG_WRITE_DATA);

    xSemaphoreTake(s_mutex, portMAX_DELAY);

    // Data-ID 0 is opgesplitst: de master zet zijn vlaggen in de hoge byte van
    // het verzoek, de slave zet de zijne in de lage byte van het antwoord.
    if (f->id == OT_ID_STATUS) {
        if (ot_is_request_type(f->type)) {
            s_status_flags = (s_status_flags & 0x00FF) | (f->data & 0xFF00);
        } else {
            s_status_flags = (s_status_flags & 0xFF00) | (f->data & 0x00FF);
        }
        s_values[0].data    = s_status_flags;
        s_values[0].last_ms = now_ms();
        s_values[0].valid   = true;
        xSemaphoreGive(s_mutex);
        return;
    }

    if (carries_value) {
        s_values[f->id].data    = f->data;
        s_values[f->id].last_ms = now_ms();
        s_values[f->id].valid   = true;
    }

    xSemaphoreGive(s_mutex);
}

bool ot_state_get(uint8_t id, ot_state_value_t *out)
{
    if (!out || !s_mutex) return false;

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    bool valid = s_values[id].valid;
    out->valid  = valid;
    out->data   = s_values[id].data;
    out->age_ms = valid ? (now_ms() - s_values[id].last_ms) : 0;
    xSemaphoreGive(s_mutex);

    return valid;
}

bool ot_state_get_float(uint8_t id, float *out, uint32_t *out_age_ms)
{
    ot_state_value_t v;
    if (!ot_state_get(id, &v)) return false;
    if (out)        *out = ot_f88(v.data);
    if (out_age_ms) *out_age_ms = v.age_ms;
    return true;
}

bool ot_state_get_u16(uint8_t id, uint16_t *out, uint32_t *out_age_ms)
{
    ot_state_value_t v;
    if (!ot_state_get(id, &v)) return false;
    if (out)        *out = v.data;
    if (out_age_ms) *out_age_ms = v.age_ms;
    return true;
}

uint16_t ot_state_status_flags(void)
{
    if (!s_mutex) return 0;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    uint16_t flags = s_status_flags;
    xSemaphoreGive(s_mutex);
    return flags;
}
