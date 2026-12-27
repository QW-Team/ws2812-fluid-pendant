idf_component_register(SRCS "main.c" "imu.c" "lsm6ds3.c" "icm42670.c"
                            "ws2812.c" "led_map.c" "sand_sim.c"
                            "attitude.c" "calib.c" "calib_math.c" "render.c"
                            "settings.c" "menu.c" "countdown.c" "stopwatch.c"
                            "showcase.c" "flame.c" "anim.c" "anim_pixel.c" "game.c" "ui_nav.c" "tap_det.c" "ui_text.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_driver_i2c esp_driver_gpio esp_driver_rmt nvs_flash esp_timer)