// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "driver/gpio.h"
#include "esp_err.h"

// Fysieke laag van het OpenTherm-protocol: Manchester, 500 µs per halve bit,
// frame = startbit + 32 databits + stopbit (34 ms).
//
// Zenden gebeurt met de RMT-hardware (exacte timing, geen busy-wait). Ontvangen
// gebeurt met een GPIO-interrupt die alleen edge-timestamps wegschrijft; een
// decoder-taak maakt daar frames van.
//
// Polariteit — overgenomen van de bewezen Arduino-library van Ihor Melnyk, die
// met deze DIYLess-adapters werkt:
//   zenden:   bit 1 = pin LAAG (500 µs) daarna HOOG (500 µs); idle = HOOG
//   ontvangen: het niveau ná de midden-bit-flank is geïnverteerd t.o.v. zenden
//              (de bus + adapter inverteren onderweg), dus bit = !niveau
// Klopt dat in jouw opstelling niet, dan zet je invert_in / invert_out om.

// ── Protocoltiming — vastgelegd door de OpenTherm-specificatie ───────────────
#define OT_HALF_BIT_US 500
#define OT_BIT_US      (2 * OT_HALF_BIT_US)
#define OT_FRAME_BITS  34   // startbit + 32 databits + stopbit

typedef struct ot_phy_s *ot_phy_handle_t;

typedef struct {
    gpio_num_t  in_gpio;
    gpio_num_t  out_gpio;
    bool        invert_in;
    bool        invert_out;
    const char *name;    // "master" of "slave", alleen voor logging
} ot_phy_config_t;

typedef struct {
    uint32_t frames_rx;      // volledig gedecodeerde frames
    uint32_t framing_errors; // afgebroken/ongeldig getimede frames
    uint32_t overruns;       // frames verloren omdat de frame-queue vol was
    uint32_t frames_tx;
} ot_phy_stats_t;

esp_err_t ot_phy_new(const ot_phy_config_t *cfg, ot_phy_handle_t *out_phy);

// Verstuurt één frame. Blokkeert tot de laatste bit de lijn uit is (~34 ms).
esp_err_t ot_phy_send(ot_phy_handle_t phy, uint32_t raw);

// Wacht op het volgende ontvangen frame. ESP_ERR_TIMEOUT als er niets komt.
esp_err_t ot_phy_recv(ot_phy_handle_t phy, uint32_t *out_raw, uint32_t timeout_ms);

// Gooit wachtende frames weg (bv. na een eigen transmissie).
void ot_phy_flush(ot_phy_handle_t phy);

// Runtime omzetten van de ingangsinversie — gebruikt door de loopback-zelftest,
// waar een direct draadje de inversie van de echte bus juist mist.
void ot_phy_set_invert_in(ot_phy_handle_t phy, bool invert);
bool ot_phy_get_invert_in(ot_phy_handle_t phy);

void ot_phy_get_stats(ot_phy_handle_t phy, ot_phy_stats_t *out);
