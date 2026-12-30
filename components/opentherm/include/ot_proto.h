// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

// OpenTherm frame (32 bits, MSB first op de bus):
//   bit 31      pariteit (even pariteit over het hele frame)
//   bits 30..28 message type
//   bits 27..24 spare (0)
//   bits 23..16 data-ID
//   bits 15..0  data-value

typedef enum {
    OT_MSG_READ_DATA      = 0,
    OT_MSG_WRITE_DATA     = 1,
    OT_MSG_INVALID_DATA   = 2,
    OT_MSG_RESERVED       = 3,
    OT_MSG_READ_ACK       = 4,
    OT_MSG_WRITE_ACK      = 5,
    OT_MSG_DATA_INVALID   = 6,
    OT_MSG_UNKNOWN_DATAID = 7,
} ot_msg_type_t;

// Hoe de 16 databits geïnterpreteerd moeten worden.
typedef enum {
    OT_FMT_UNKNOWN = 0,
    OT_FMT_FLAG8_FLAG8, // twee bytes met losse vlaggen
    OT_FMT_FLAG8_U8,    // vlaggen (HB) + getal (LB)
    OT_FMT_F88,         // signed vaste komma, 1/256
    OT_FMT_U16,
    OT_FMT_S16,
    OT_FMT_U8_U8,
    OT_FMT_S8_S8,
} ot_fmt_t;

typedef struct {
    uint32_t      raw;
    ot_msg_type_t type;
    uint8_t       id;
    uint16_t      data;
} ot_frame_t;

typedef struct {
    const char *name;  // NULL voor onbekende/gereserveerde ID's
    const char *unit;  // "" als eenheidloos
    ot_fmt_t    fmt;
} ot_msg_info_t;

// ── Frame-bewerkingen ────────────────────────────────────────────────────────

// Even pariteit: een geldig frame heeft een even aantal enen.
bool     ot_parity_ok(uint32_t raw);

// Zet bit 31 zo dat het frame even pariteit krijgt.
uint32_t ot_apply_parity(uint32_t raw);

// Splitst een ruw frame op. Geeft ESP_ERR_INVALID_CRC bij een pariteitsfout.
esp_err_t ot_frame_parse(uint32_t raw, ot_frame_t *out);

uint32_t ot_frame_build(ot_msg_type_t type, uint8_t id, uint16_t data);

// Een verzoek komt van de master, een antwoord van de slave.
bool ot_is_request_type(ot_msg_type_t type);
bool ot_is_response_type(ot_msg_type_t type);

// ── Data-conversie ───────────────────────────────────────────────────────────

float   ot_f88(uint16_t data);   // signed vaste komma 1/256
int16_t ot_s16(uint16_t data);

// ── Beschrijvingen ───────────────────────────────────────────────────────────

const ot_msg_info_t *ot_msg_info(uint8_t id);
const char          *ot_msg_name(uint8_t id);        // "ID 42" bij onbekend
const char          *ot_msg_type_name(ot_msg_type_t type);

// Schrijft een leesbare weergave van de datawaarde ("52.5 °C", "CH DHW flame").
// Geeft het aantal geschreven tekens terug (exclusief '\0').
int ot_format_value(const ot_frame_t *f, char *buf, size_t buflen);

// ── Statusvlaggen (data-ID 0) ────────────────────────────────────────────────

#define OT_STATUS_M_CH_ENABLE      (1u << 8)
#define OT_STATUS_M_DHW_ENABLE     (1u << 9)
#define OT_STATUS_M_COOLING_ENABLE (1u << 10)
#define OT_STATUS_M_OTC_ACTIVE     (1u << 11)
#define OT_STATUS_M_CH2_ENABLE     (1u << 12)

#define OT_STATUS_S_FAULT          (1u << 0)
#define OT_STATUS_S_CH_ACTIVE      (1u << 1)
#define OT_STATUS_S_DHW_ACTIVE     (1u << 2)
#define OT_STATUS_S_FLAME          (1u << 3)
#define OT_STATUS_S_COOLING        (1u << 4)
#define OT_STATUS_S_CH2_ACTIVE     (1u << 5)
#define OT_STATUS_S_DIAGNOSTIC     (1u << 6)

// ── Veelgebruikte data-ID's ──────────────────────────────────────────────────

#define OT_ID_STATUS               0
#define OT_ID_CONTROL_SETPOINT     1
#define OT_ID_SLAVE_CONFIG         3
#define OT_ID_FAULT_FLAGS          5
#define OT_ID_REMOTE_OVERRIDE      9
#define OT_ID_MAX_MODULATION      14
#define OT_ID_ROOM_SETPOINT       16
#define OT_ID_MODULATION          17
#define OT_ID_CH_PRESSURE         18
#define OT_ID_DHW_FLOW_RATE       19
#define OT_ID_ROOM_TEMP           24
#define OT_ID_BOILER_TEMP         25
#define OT_ID_DHW_TEMP            26
#define OT_ID_OUTSIDE_TEMP        27
#define OT_ID_RETURN_TEMP         28
#define OT_ID_EXHAUST_TEMP        33
#define OT_ID_DHW_SETPOINT        56
#define OT_ID_MAX_CH_SETPOINT     57
#define OT_ID_OEM_DIAGNOSTIC     115
#define OT_ID_BURNER_STARTS      116
#define OT_ID_CH_PUMP_STARTS     117
#define OT_ID_DHW_BURNER_STARTS  119
#define OT_ID_BURNER_HOURS       120
#define OT_ID_CH_PUMP_HOURS      121
#define OT_ID_DHW_BURNER_HOURS   123
