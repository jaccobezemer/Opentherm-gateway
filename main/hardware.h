#ifndef HARDWARE_H
#define HARDWARE_H

#include "driver/gpio.h"

// ── Seeed XIAO ESP32-S3 ──────────────────────────────────────────────────────
// Vermijden: GPIO3 (D2, strapping/JTAG), GPIO43/44 (D6/D7, UART-console),
// GPIO0 (BOOT). GPIO5/6 (D4/D5) blijven vrij voor I2C.
//
// De DIYLess-kit bestaat uit twee shields:
//   Master shield → naar de KETEL   (gateway doet zich voor als thermostaat)
//   Slave  shield → naar de THERMOSTAAT (gateway doet zich voor als ketel)

// ── OpenTherm master-zijde (richting ketel) ──────────────────────────────────
#define OT_MASTER_IN_GPIO     GPIO_NUM_1    // D0  — antwoord van de ketel binnen
#define OT_MASTER_OUT_GPIO    GPIO_NUM_2    // D1  — verzoek naar de ketel uit

// ── OpenTherm slave-zijde (richting thermostaat) ─────────────────────────────
#define OT_SLAVE_IN_GPIO      GPIO_NUM_7    // D8  — verzoek van de thermostaat binnen
#define OT_SLAVE_OUT_GPIO     GPIO_NUM_8    // D9  — antwoord naar de thermostaat uit

// ── Optioneel: DS18B20 uit de kit ────────────────────────────────────────────
#define OT_DS18B20_GPIO       GPIO_NUM_9    // D10 — 1-Wire (nog niet gebruikt)

// ── OpenTherm bit-timing (vast door de protocolspecificatie) ─────────────────
#define OT_HALF_BIT_US        500           // Manchester halve bit
#define OT_BIT_US             (2 * OT_HALF_BIT_US)
#define OT_FRAME_BITS         34            // startbit + 32 databits + stopbit

// Een slave moet binnen 800 ms antwoorden; de master hertransmiteert elke ~1 s.
#define OT_RESPONSE_TIMEOUT_MS 800

#endif // HARDWARE_H
