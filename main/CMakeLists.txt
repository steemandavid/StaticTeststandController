idf_component_register(
    SRCS main.c sampler.c inputs.c clock.c indicator.c settings.c logic.c store.c web.c wifi.c
         core/frame.c core/rlc_decoder.c core/tracker.c core/results.c
    INCLUDE_DIRS .
    EMBED_TXTFILES web/index.html
    REQUIRES driver esp_driver_gptimer esp_driver_spi esp_driver_gpio esp_driver_i2c esp_driver_sdspi esp_adc
             esp_wifi esp_netif esp_event esp_http_server nvs_flash fatfs wear_levelling sdmmc json esp_timer esp_psram)
