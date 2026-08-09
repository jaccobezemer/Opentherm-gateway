idf_component_register(
    SRCS
        "main.c"
        "opentherm/ot_proto.c"
        "opentherm/ot_phy.c"
        "opentherm/ot_gateway.c"
        "ot_state/ot_state.c"
        "ot_log/ot_log.c"
        "settings/settings.c"
        "wifi/wifi_manager.c"
        "wifi/captive_portal.c"
        "wifi/dns_hijack.c"
        "time/time_sync.c"
        "ota/ota_server.c"
    INCLUDE_DIRS
        "." "opentherm" "ot_state" "ot_log" "settings" "wifi" "time" "ota"
    REQUIRES
        cjson driver esp_timer nvs_flash esp_wifi esp_event esp_netif
        esp_http_server app_update lwip mdns
)
