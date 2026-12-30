// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <stdbool.h>
#include <time.h>
#include "esp_err.h"

esp_err_t time_sync_init(void);
bool      time_sync_is_synced(void);
bool      time_sync_get_localtime(struct tm *out_tm);
