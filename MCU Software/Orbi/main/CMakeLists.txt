idf_component_register(
    SRCS "main.cpp"
         "syscore/sys.cpp" "syscore/tasks.cpp" "syscore/pwr.cpp"
         "link/hid.cpp" "link/usb_hid.cpp" "link/ble_hid.cpp" "link/esp_hid_gap.c"
         "joystick/motion.cpp" "joystick/joystick.cpp"
         "cfg/config.cpp" "cfg/cfg_rw.cpp" "cfg/cfg_ble.cpp" "cfg/cfg_usb.cpp"
         "gpio/led.cpp" "gpio/key.cpp"

    INCLUDE_DIRS "." "syscore" "link" "joystick" "cfg" "gpio"

    REQUIRES esp_driver_gpio esp_timer
             bt esp_hid esp_tinyusb
             nvs_flash
             tmag3001 ws2812 axp202
)
