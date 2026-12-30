// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ot_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"
#include <string.h>

#define LOG_CAPACITY CONFIG_OT_LOG_ENTRIES

static ot_log_entry_t    s_entries[LOG_CAPACITY];
static uint32_t          s_next_seq;   // volgnummer van de volgende entry
static SemaphoreHandle_t s_mutex;

void ot_log_init(void)
{
    if (s_mutex) return;
    memset(s_entries, 0, sizeof(s_entries));
    s_next_seq = 0;
    s_mutex    = xSemaphoreCreateMutex();
}

void ot_log_add(char dir, uint32_t raw, bool parity_ok)
{
    if (!s_mutex) return;

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    ot_log_entry_t *e = &s_entries[s_next_seq % LOG_CAPACITY];
    e->seq       = s_next_seq;
    e->ts_us     = esp_timer_get_time();
    e->raw       = raw;
    e->dir       = dir;
    e->parity_ok = parity_ok;
    s_next_seq++;
    xSemaphoreGive(s_mutex);
}

uint32_t ot_log_next_seq(void)
{
    if (!s_mutex) return 0;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    uint32_t seq = s_next_seq;
    xSemaphoreGive(s_mutex);
    return seq;
}

size_t ot_log_since(uint32_t from_seq, ot_log_entry_t *out, size_t max_entries)
{
    if (!s_mutex || !out || max_entries == 0) return 0;

    xSemaphoreTake(s_mutex, portMAX_DELAY);

    uint32_t oldest = s_next_seq > LOG_CAPACITY ? s_next_seq - LOG_CAPACITY : 0;
    if (from_seq < oldest) from_seq = oldest;   // uit de ring gelopen

    size_t n = 0;
    for (uint32_t seq = from_seq; seq < s_next_seq && n < max_entries; seq++) {
        out[n++] = s_entries[seq % LOG_CAPACITY];
    }

    xSemaphoreGive(s_mutex);
    return n;
}
