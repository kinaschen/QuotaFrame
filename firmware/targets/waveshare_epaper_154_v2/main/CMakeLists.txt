idf_component_register(
    SRCS "app_main.cpp" "board.cpp" "canvas.cpp" "display.cpp" "panel_logic.cpp"
         "screens.cpp" "touch_logic.cpp" "vendor/epaper.cpp"
    INCLUDE_DIRS "."
    REQUIRES usage_core usage_ble usage_ota usage_rtc nvs_flash esp_driver_i2c
             esp_driver_spi esp_driver_gpio esp_adc esp_timer esp_system esp_hw_support esp_pm)
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
