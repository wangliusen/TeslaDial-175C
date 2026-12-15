idf_component_register(
    SRCS "app.cpp" "ui.cpp" "paint.cpp" "radio.cpp" "link.cpp" "faces.cpp"
         "facepack.cpp" "face_device.cpp" "inertial.cpp" "motion.cpp" "glass.cpp"
         "../render/halo_a3d/halo.cpp" "vin_portal.cpp"
    EMBED_TXTFILES "vin.html"
    INCLUDE_DIRS "." "../render/halo_a3d"
    REQUIRES bt nvs_flash esp_timer esp_lcd teslable esp_psram esp_driver_i2c
    PRIV_REQUIRES waveshare__esp_lcd_touch_cst9217 esp_driver_gpio esp_wifi esp_event esp_netif
                  esp_http_server lwip esp_hw_support lvgl__lvgl)
target_include_directories(${COMPONENT_LIB} SYSTEM PRIVATE "../third_party/a3d/src")
target_compile_options(${COMPONENT_LIB} PRIVATE -fstack-usage)
# Locally relax floating point only for the bounded rendering coordinates.
# IMU validation and telemetry must retain normal finite/NaN handling.
set_source_files_properties("../render/halo_a3d/halo.cpp" PROPERTIES COMPILE_OPTIONS "-O3;-ffast-math")

# Optimize the RGB565 compositing and projection loops without fast-math.
set_source_files_properties("faces.cpp" "glass.cpp" PROPERTIES COMPILE_OPTIONS "-O3")

# Set TESLADIAL_SCANLINE=OFF at configure time for the original A3D renderer.
option(TESLADIAL_SCANLINE "Use the S3 scanline 3D renderer for Halo" ON)
if(TESLADIAL_SCANLINE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE HALO_SCANLINE=1)
endif()
