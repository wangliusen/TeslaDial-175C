idf_component_register(
    SRCS "app.cpp" "ui.cpp" "dials.cpp" "render.cpp" "idle83.cpp" "sheets.cpp" "paint.cpp"
         "radio.cpp" "link.cpp" "inertial.cpp" "motion.cpp" "vin_portal.cpp"
    EMBED_FILES "movies.bin" "idle83.bin"
    EMBED_TXTFILES "vin.html"
    INCLUDE_DIRS "."
    REQUIRES bt nvs_flash esp_timer esp_lcd teslable esp_psram esp_driver_i2c
    PRIV_REQUIRES spi_flash esp_driver_usb_serial_jtag waveshare__esp_lcd_touch_cst9217 esp_driver_gpio esp_wifi esp_event esp_netif
                  esp_http_server lwip esp_hw_support lvgl__lvgl)
target_compile_options(${COMPONENT_LIB} PRIVATE -fstack-usage)
set_source_files_properties("app.cpp" "dials.cpp" "render.cpp" "idle83.cpp" "sheets.cpp" "paint.cpp" PROPERTIES COMPILE_OPTIONS "-O3")
