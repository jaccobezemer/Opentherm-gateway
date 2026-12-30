// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "driver/gpio.h"
#include "esp_err.h"
#include "ot_phy.h"

// De gateway zit in-line tussen thermostaat en ketel:
//
//   thermostaat ──► slave-shield ──► [ESP] ──► master-shield ──► ketel
//               ◄──              ◄──      ◄──
//
// In v1 wordt elk frame ONGEWIJZIGD doorgegeven. Er wordt alleen meegelezen.

// Een slave moet binnen 800 ms antwoorden; de master hertransmiteert elke ~1 s.
#define OT_RESPONSE_TIMEOUT_MS 800

typedef struct {
    uint32_t requests;           // van de thermostaat ontvangen en doorgestuurd
    uint32_t responses;          // van de ketel ontvangen en teruggestuurd
    uint32_t response_timeouts;  // ketel antwoordde niet binnen de tijd
    uint32_t parity_errors;      // frames met pariteitsfout (niet doorgestuurd)
} ot_gateway_stats_t;

// Bordafhankelijke configuratie. De component kent geen pinnen of instellingen
// van zichzelf; de applicatie geeft ze door.
typedef struct {
    gpio_num_t master_in;    // antwoord van de ketel binnen
    gpio_num_t master_out;   // verzoek naar de ketel uit
    gpio_num_t slave_in;     // verzoek van de thermostaat binnen
    gpio_num_t slave_out;    // antwoord naar de thermostaat uit

    bool invert_master_in;
    bool invert_master_out;
    bool invert_slave_in;
    bool invert_slave_out;
} ot_gateway_config_t;

esp_err_t ot_gateway_init(const ot_gateway_config_t *cfg);
esp_err_t ot_gateway_start(void);

// Elk doorgegeven frame naar de seriële monitor loggen (luidruchtig: ~2 Hz).
// Mag op elk moment omgezet worden.
void ot_gateway_set_verbose(bool enabled);

void ot_gateway_get_stats(ot_gateway_stats_t *out);
void ot_gateway_get_phy_stats(ot_phy_stats_t *out_master, ot_phy_stats_t *out_slave);
void ot_gateway_log_stats(void);

// Loopback-zelftest zonder CV: verbind OT_MASTER_OUT met OT_SLAVE_IN en roep
// dit aan. Er worden `count` frames verstuurd op de master-poort en op de
// slave-poort teruggelezen. Een direct draadje mist de inversie van de echte
// bus, dus de ingangsinversie wordt tijdelijk omgezet en daarna hersteld.
//
// Kan alleen draaien als er geen thermostaat aangesloten is: de gateway-taak
// wordt tijdens de test gepauzeerd.
esp_err_t ot_gateway_selftest(int count, int *out_ok, char *msg, size_t msglen);
