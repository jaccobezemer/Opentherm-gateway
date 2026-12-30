// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    char wifi_ssid[33];
    char wifi_password[65];

    // Signaalinversie per OpenTherm-poort. De DIYLess-adapters inverteren, maar
    // master- en slave-shield gedragen zich niet gelijk — daarom instelbaar
    // zonder herflashen. Wordt pas toegepast bij de volgende herstart.
    bool invert_master_in;
    bool invert_master_out;
    bool invert_slave_in;
    bool invert_slave_out;

    // Elk doorgegeven frame naar de seriële monitor loggen (luidruchtig: ~2 Hz).
    bool log_verbose;

    // Zelf het tapwaterdebiet bij de ketel opvragen. Standaard uit: dan stuurt
    // de gateway niets uit zichzelf.
    bool dhw_flow_poll;
} settings_t;

esp_err_t         settings_init(void);
const settings_t *settings_get(void);
esp_err_t         settings_set_wifi(const char *ssid, const char *password);
esp_err_t         settings_set_invert(bool master_in, bool master_out, bool slave_in, bool slave_out);
esp_err_t         settings_set_log_verbose(bool enabled);
esp_err_t         settings_set_dhw_flow_poll(bool enabled);
esp_err_t         settings_reset(void);
