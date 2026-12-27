file(GLOB CORE ../core/*.cpp)
idf_component_register(SRCS main.cpp input.cpp keyboard.cpp net_world.cpp platform_esp.cpp recorder.cpp red_button.cpp report.cpp scanner.cpp settings.cpp speaker.cpp updates.cpp usb_drive.cpp ${CORE}
  INCLUDE_DIRS . ../core
  LDFRAGMENTS linker.lf
  REQUIRES M5Unified M5GFX microlink nvs_flash esp_wifi esp_http_client esp-tls esp_driver_usb_serial_jtag mbedtls lwip esp_pm bt esp_hid esp_driver_gpio espcoredump esp_partition app_update esp_app_format tinyusb)
target_include_directories(${COMPONENT_LIB} SYSTEM PRIVATE ../components/ArduinoJson/src)
# ArduinoJson's handles are small copies, so GCC's warning about its loops is a false alarm.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-dangling-reference)
