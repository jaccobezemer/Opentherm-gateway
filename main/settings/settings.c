// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "settings.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"
#include <string.h>

static const char *TAG    = "settings";
static const char *NVS_NS = "otgw";

static settings_t        s_settings;
static SemaphoreHandle_t s_mutex;
static bool              s_initialized = false;

static void load_defaults(void)
{
    strlcpy(s_settings.wifi_ssid,     CONFIG_OTGW_WIFI_SSID,     sizeof(s_settings.wifi_ssid));
    strlcpy(s_settings.wifi_password, CONFIG_OTGW_WIFI_PASSWORD, sizeof(s_settings.wifi_password));

#ifdef CONFIG_OTGW_INVERT_MASTER_IN
    s_settings.invert_master_in = true;
#else
    s_settings.invert_master_in = false;
#endif
#ifdef CONFIG_OTGW_INVERT_MASTER_OUT
    s_settings.invert_master_out = true;
#else
    s_settings.invert_master_out = false;
#endif
#ifdef CONFIG_OTGW_INVERT_SLAVE_IN
    s_settings.invert_slave_in = true;
#else
    s_settings.invert_slave_in = false;
#endif
#ifdef CONFIG_OTGW_INVERT_SLAVE_OUT
    s_settings.invert_slave_out = true;
#else
    s_settings.invert_slave_out = false;
#endif

    s_settings.log_verbose   = false;
    s_settings.dhw_flow_poll = false;
}

static void load_bool(nvs_handle_t h, const char *key, bool *out)
{
    uint8_t v;
    if (nvs_get_u8(h, key, &v) == ESP_OK) *out = (v != 0);
}

static void load_from_nvs(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        ESP_LOGI(TAG, "Geen NVS-data gevonden, defaults worden gebruikt.");
        return;
    }

    size_t len = sizeof(s_settings.wifi_ssid);
    nvs_get_str(h, "ssid", s_settings.wifi_ssid, &len);

    len = sizeof(s_settings.wifi_password);
    nvs_get_str(h, "pass", s_settings.wifi_password, &len);

    load_bool(h, "inv_m_in",  &s_settings.invert_master_in);
    load_bool(h, "inv_m_out", &s_settings.invert_master_out);
    load_bool(h, "inv_s_in",  &s_settings.invert_slave_in);
    load_bool(h, "inv_s_out", &s_settings.invert_slave_out);
    load_bool(h, "log_verb",  &s_settings.log_verbose);
    load_bool(h, "flow_poll", &s_settings.dhw_flow_poll);

    nvs_close(h);
}

esp_err_t settings_init(void)
{
    if (s_initialized) return ESP_OK;

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS wissen...");
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    s_mutex = xSemaphoreCreateMutex();
    if (!s_mutex) return ESP_ERR_NO_MEM;

    load_defaults();
    load_from_nvs();

    s_initialized = true;
    ESP_LOGI(TAG, "Settings geladen (SSID: '%s', inversie m=%d/%d s=%d/%d)",
             s_settings.wifi_ssid,
             s_settings.invert_master_in, s_settings.invert_master_out,
             s_settings.invert_slave_in,  s_settings.invert_slave_out);
    return ESP_OK;
}

const settings_t *settings_get(void)
{
    return &s_settings;
}

esp_err_t settings_set_wifi(const char *ssid, const char *password)
{
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_mutex, portMAX_DELAY);

    nvs_handle_t h;
    esp_err_t ret = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (ret != ESP_OK) { xSemaphoreGive(s_mutex); return ret; }

    if (ssid) {
        strlcpy(s_settings.wifi_ssid, ssid, sizeof(s_settings.wifi_ssid));
        nvs_set_str(h, "ssid", s_settings.wifi_ssid);
    }
    if (password) {
        strlcpy(s_settings.wifi_password, password, sizeof(s_settings.wifi_password));
        nvs_set_str(h, "pass", s_settings.wifi_password);
    }

    nvs_commit(h);
    nvs_close(h);
    xSemaphoreGive(s_mutex);
    return ESP_OK;
}

esp_err_t settings_set_invert(bool master_in, bool master_out, bool slave_in, bool slave_out)
{
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_mutex, portMAX_DELAY);

    s_settings.invert_master_in  = master_in;
    s_settings.invert_master_out = master_out;
    s_settings.invert_slave_in   = slave_in;
    s_settings.invert_slave_out  = slave_out;

    nvs_handle_t h;
    esp_err_t ret = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (ret == ESP_OK) {
        nvs_set_u8(h, "inv_m_in",  master_in);
        nvs_set_u8(h, "inv_m_out", master_out);
        nvs_set_u8(h, "inv_s_in",  slave_in);
        nvs_set_u8(h, "inv_s_out", slave_out);
        nvs_commit(h);
        nvs_close(h);
    }

    xSemaphoreGive(s_mutex);
    ESP_LOGI(TAG, "Inversie opgeslagen: master in=%d out=%d, slave in=%d out=%d",
             master_in, master_out, slave_in, slave_out);
    return ret;
}

esp_err_t settings_set_log_verbose(bool enabled)
{
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_mutex, portMAX_DELAY);

    s_settings.log_verbose = enabled;

    nvs_handle_t h;
    esp_err_t ret = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (ret == ESP_OK) {
        nvs_set_u8(h, "log_verb", enabled);
        nvs_commit(h);
        nvs_close(h);
    }

    xSemaphoreGive(s_mutex);
    ESP_LOGI(TAG, "Verbose logging: %s", enabled ? "aan" : "uit");
    return ret;
}

esp_err_t settings_set_dhw_flow_poll(bool enabled)
{
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_mutex, portMAX_DELAY);

    s_settings.dhw_flow_poll = enabled;

    nvs_handle_t h;
    esp_err_t ret = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (ret == ESP_OK) {
        nvs_set_u8(h, "flow_poll", enabled);
        nvs_commit(h);
        nvs_close(h);
    }

    xSemaphoreGive(s_mutex);
    ESP_LOGI(TAG, "Tapwaterdebiet opvragen: %s", enabled ? "aan" : "uit");
    return ret;
}

esp_err_t settings_reset(void)
{
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_mutex, portMAX_DELAY);

    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
    }
    load_defaults();
    xSemaphoreGive(s_mutex);
    ESP_LOGW(TAG, "Instellingen teruggezet naar fabrieksinstellingen");
    return ESP_OK;
}
