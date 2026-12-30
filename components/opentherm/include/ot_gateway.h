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
// Elk frame tussen thermostaat en ketel wordt ONGEWIJZIGD doorgegeven. Alleen als
// ot_gateway_set_dhw_flow_poll() aan staat, stelt de gateway daarnaast zelf een
// leesvraag aan de ketel, in de stilte tussen twee verzoeken van de thermostaat.

// Een slave moet binnen 800 ms antwoorden; de master hertransmiteert elke ~1 s.
#define OT_RESPONSE_TIMEOUT_MS 800

typedef struct {
    uint32_t requests;           // van de thermostaat ontvangen en doorgestuurd
    uint32_t responses;          // van de ketel ontvangen en teruggestuurd
    uint32_t response_timeouts;  // ketel antwoordde niet binnen de tijd
    uint32_t parity_errors;      // frames met pariteitsfout (niet doorgestuurd)
    uint32_t own_queries;        // eigen vragen naar het tapwaterdebiet
    uint32_t own_replies;        // geldige antwoorden daarop
} ot_gateway_stats_t;

typedef enum {
    OT_FLOW_OFF = 0,
    OT_FLOW_WAITING,       // aan, nog geen uitsluitsel van de ketel
    OT_FLOW_OK,            // ketel kent data-ID 19
    OT_FLOW_UNSUPPORTED,   // ketel antwoordt Unknown-DataId; opvragen gestopt
    OT_FLOW_NO_ANSWER,     // geen bruikbaar antwoord; elke 10 minuten opnieuw
} ot_flow_state_t;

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

// Zelf periodiek het tapwaterdebiet (data-ID 19) bij de ketel opvragen. Standaard
// uit. Alleen lezen; het antwoord komt in ot_state en gaat niet naar de
// thermostaat. Mag op elk moment omgezet worden; aanzetten begint opnieuw met
// proberen.
void            ot_gateway_set_dhw_flow_poll(bool enabled);
ot_flow_state_t ot_gateway_get_dhw_flow_state(void);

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
