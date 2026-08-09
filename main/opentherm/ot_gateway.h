#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "ot_phy.h"

// De gateway zit in-line tussen thermostaat en ketel:
//
//   thermostaat ──► slave-shield ──► [ESP] ──► master-shield ──► ketel
//               ◄──              ◄──      ◄──
//
// In v1 wordt elk frame ONGEWIJZIGD doorgegeven. Er wordt alleen meegelezen.

typedef struct {
    uint32_t requests;           // van de thermostaat ontvangen en doorgestuurd
    uint32_t responses;          // van de ketel ontvangen en teruggestuurd
    uint32_t response_timeouts;  // ketel antwoordde niet binnen de tijd
    uint32_t parity_errors;      // frames met pariteitsfout (niet doorgestuurd)
} ot_gateway_stats_t;

esp_err_t ot_gateway_init(void);
esp_err_t ot_gateway_start(void);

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
