// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Ringbuffer met de laatst gepasseerde OpenTherm-frames. Elke entry krijgt een
// oplopend volgnummer zodat de webinterface incrementeel kan ophalen zonder
// dubbele of gemiste regels.

typedef struct {
    uint32_t seq;
    int64_t  ts_us;      // esp_timer_get_time() bij ontvangst
    uint32_t raw;
    char     dir;        // 'T' = thermostaat -> ketel, 'B' = ketel -> thermostaat,
                         // 'G' = eigen vraag van de gateway en het antwoord erop
    bool     parity_ok;
} ot_log_entry_t;

void ot_log_init(void);
void ot_log_add(char dir, uint32_t raw, bool parity_ok);

// Volgnummer dat de eerstvolgende toe te voegen entry krijgt.
uint32_t ot_log_next_seq(void);

// Kopieert entries met seq >= from_seq, oudste eerst, maximaal max_entries.
// Geeft het aantal gekopieerde entries terug. Is from_seq te oud (uit de ring
// gelopen), dan wordt bij de oudst beschikbare entry begonnen.
size_t ot_log_since(uint32_t from_seq, ot_log_entry_t *out, size_t max_entries);
