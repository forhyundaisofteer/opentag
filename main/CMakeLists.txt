idf_component_register(
    SRCS
        "app_main.c"
        "ble_adv.c"
        "key_mgmt.c"
        "power_mgmt.c"
    INCLUDE_DIRS "."
    REQUIRES
        nvs_flash
        bt
        esp_timer
        esp_system
        freertos
        log
        uECC
    PRIV_REQUIRES
        esp_driver_gpio
)
