if(CONFIG_POCKET_NO_BOARD)
    set(hardware ../test/bench.c)
else()
    set(hardware board.c wifi.c)
endif()
idf_component_register(SRCS main.c gfx.c ui.c logic.c store.c net.c web.c ${hardware}
    INCLUDE_DIRS .
    EMBED_TXTFILES page.html
    PRIV_REQUIRES esp_lcd esp_driver_gpio esp_driver_i2c esp_driver_ledc esp_timer esp_wifi esp_event esp_netif nvs_flash
                  esp_http_client esp_http_server esp-tls mbedtls json lwip esp_partition esp_psram esp_rom esp_hw_support esp_eth)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation)
# The pictures and letters live in their own part of the flash.
esptool_py_flash_to_partition(flash assets ${PROJECT_DIR}/assets.bin)
