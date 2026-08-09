idf_component_register(
    SRCS
        "ot_proto.c"
        "ot_phy.c"
        "ot_gateway.c"
        "ot_state.c"
        "ot_log.c"
    INCLUDE_DIRS
        "include"
    REQUIRES
        driver esp_timer
)
