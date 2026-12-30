// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "captive_portal.h"
#include "hardware.h"
#include "ot_gateway.h"
#include "ot_log.h"
#include "ot_state.h"
#include "ota_server.h"
#include "settings.h"
#include "time_sync.h"
#include "wifi_manager.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "otgw";

/* ── WiFi ────────────────────────────────────────────────────────────── */

// Netwerkdiensten pas opstarten als er een IP is. Kortlevende taak, want dit
// mag niet in de WiFi-event-handler zelf gebeuren.
static void wifi_startup_task(void *arg)
{
    time_sync_init();
    ota_server_start();
    vTaskDelete(NULL);
}

static void wifi_event_cb(wifi_mgr_event_t event, void *arg)
{
    switch (event) {
    case WIFI_MGR_EVENT_CONNECTED:
        ESP_LOGI(TAG, "WiFi verbonden — %s", wifi_manager_get_ip_str());
        xTaskCreate(wifi_startup_task, "wifi_startup", 4096, NULL, 5, NULL);
        break;

    case WIFI_MGR_EVENT_DISCONNECTED:
        // De gateway blijft gewoon doorgeven; alleen de webinterface is weg.
        break;

    case WIFI_MGR_EVENT_NO_CREDENTIALS:
        ESP_LOGW(TAG, "Geen WiFi-credentials — setup-AP starten");
        wifi_manager_start_ap();
        captive_portal_start();
        break;
    }
}

/* ── Entry Point ─────────────────────────────────────────────────────── */

void app_main(void)
{
    ESP_ERROR_CHECK(settings_init());
    ot_log_init();
    ot_state_init();

    // De opentherm-component kent geen pinnen of instellingen van zichzelf —
    // die komen hiervandaan.
    const settings_t *cfg = settings_get();
    ot_gateway_config_t gw_cfg = {
        .master_in          = OT_MASTER_IN_GPIO,
        .master_out         = OT_MASTER_OUT_GPIO,
        .slave_in           = OT_SLAVE_IN_GPIO,
        .slave_out          = OT_SLAVE_OUT_GPIO,
        .invert_master_in   = cfg->invert_master_in,
        .invert_master_out  = cfg->invert_master_out,
        .invert_slave_in    = cfg->invert_slave_in,
        .invert_slave_out   = cfg->invert_slave_out,
    };
    ot_gateway_set_verbose(cfg->log_verbose);
    ot_gateway_set_dhw_flow_poll(cfg->dhw_flow_poll);

    // OpenTherm eerst, WiFi daarna: de CV moet blijven werken ook als het
    // netwerk niet beschikbaar is.
    ESP_ERROR_CHECK(ot_gateway_init(&gw_cfg));
    ESP_ERROR_CHECK(ot_gateway_start());

    ESP_ERROR_CHECK(wifi_manager_init(wifi_event_cb));
    ESP_ERROR_CHECK(wifi_manager_start());

    ESP_LOGI(TAG, "Initialisatie compleet.");

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(60 * 1000));
        ot_gateway_log_stats();
    }
}
