// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "ot_proto.h"

// Laatst geziene waarde per data-ID. Bewust generiek: elke ID die over de bus
// komt wordt bewaard, ook de exotische die deze ketel toevallig gebruikt.

typedef struct {
    bool     valid;
    uint16_t data;
    uint32_t age_ms;   // hoe lang geleden deze waarde binnenkwam
} ot_state_value_t;

void ot_state_init(void);

// Verwerkt een frame. Alleen frames die daadwerkelijk een waarde dragen
// (READ-ACK, WRITE-ACK, WRITE-DATA) worden opgeslagen.
void ot_state_update(const ot_frame_t *f);

bool ot_state_get(uint8_t id, ot_state_value_t *out);

// Handige afgeleiden voor de statuspagina. Geven false als de ID nog nooit
// gezien is.
bool ot_state_get_float(uint8_t id, float *out, uint32_t *out_age_ms);
bool ot_state_get_u16(uint8_t id, uint16_t *out, uint32_t *out_age_ms);

// Samengevoegde statusvlaggen (data-ID 0): master-vlaggen uit het verzoek,
// slave-vlaggen uit het antwoord.
uint16_t ot_state_status_flags(void);
