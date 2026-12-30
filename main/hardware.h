// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef HARDWARE_H
#define HARDWARE_H

#include "driver/gpio.h"

// ── LilyGO T7-S3 (ESP32-S3-WROOM-1-N16R8) ────────────────────────────────────
// De opdruk op het bord is het GPIO-nummer. Alle vier de signaalpinnen zitten in
// de binnenste rijen.
//
// Vermijden:
//   GPIO0            BOOT-knop
//   GPIO2            accuspanningsdeler (2x 100k + 100 nF)
//   GPIO3, 45, 46    strapping
//   GPIO17           groene LED met 2k naar GND, belast een ingang
//   GPIO19/20        USB (niet op de header)
//   GPIO35/36/37     octal PSRAM (niet op de header)
//   GPIO39 t/m 42    JTAG (opdruk TCK/TDO/TDI/TMS)
//   GPIO43/44        UART-console (opdruk TXD/RXD)
// GPIO13/14 zitten ook op de Qwiic-connector: laat die leeg. GPIO5/6 blijven vrij
// voor I2C (GPIO6 heeft opdruk CLK).
//
// De DIYLess-kit bestaat uit twee shields:
//   Master shield → naar de KETEL   (gateway doet zich voor als thermostaat)
//   Slave  shield → naar de THERMOSTAAT (gateway doet zich voor als ketel)

// ── OpenTherm master-zijde (richting ketel) ──────────────────────────────────
#define OT_MASTER_IN_GPIO     GPIO_NUM_13   // antwoord van de ketel binnen
#define OT_MASTER_OUT_GPIO    GPIO_NUM_14   // verzoek naar de ketel uit

// ── OpenTherm slave-zijde (richting thermostaat) ─────────────────────────────
#define OT_SLAVE_IN_GPIO      GPIO_NUM_18   // verzoek van de thermostaat binnen
#define OT_SLAVE_OUT_GPIO     GPIO_NUM_8    // antwoord naar de thermostaat uit

// ── Optioneel: DS18B20 uit de kit ────────────────────────────────────────────
#define OT_DS18B20_GPIO       GPIO_NUM_9    // 1-Wire (nog niet gebruikt)

// De protocoltiming (half-bit, framelengte, antwoordtimeout) staat niet hier
// maar in de opentherm-component — dat is protocol, geen bord.

#endif // HARDWARE_H
