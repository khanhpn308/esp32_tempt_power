idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES mb_master json_utils time_utils
             esp_wifi esp_event esp_netif nvs_flash
             driver
)