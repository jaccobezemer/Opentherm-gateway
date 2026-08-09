idf_component_register(
    SRCS
        "main.c"
        "settings/settings.c"
        "wifi/wifi_manager.c"
        "wifi/captive_portal.c"
        "wifi/dns_hijack.c"
        "time/time_sync.c"
        "ota/ota_server.c"
    INCLUDE_DIRS
        "." "settings" "wifi" "time" "ota"
    REQUIRES
        opentherm cjson driver esp_timer nvs_flash esp_wifi esp_event esp_netif
        esp_http_server app_update lwip mdns
)
