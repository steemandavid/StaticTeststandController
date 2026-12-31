/* Static test stand data logger. It records; it can never arm or fire (FSD 1.2). */
#include "clock.h"
#include "config.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "indicator.h"
#include "inputs.h"
#include "logic.h"
#include "nvs_flash.h"
#include "sampler.h"
#include "settings.h"
#include "store.h"
#include "version.h"
#include "web.h"
#include "wifi.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* USB console: "status", "wifi" (shows the access point password), "wifi reset" */
static void console(void *arg)
{
    char line[32];
    size_t n = 0;
    fcntl(fileno(stdin), F_SETFL, O_NONBLOCK);
    for (;;) {
        char c;
        if (read(fileno(stdin), &c, 1) != 1) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }
        if (c != '\n' && c != '\r') { if (n < sizeof(line) - 1) line[n++] = c; continue; }
        line[n] = 0;
        n = 0;
        if (!strcmp(line, "status")) { char *t = web_status_text(); printf("%s\n", t ? t : "?"); free(t); }
        else if (!strcmp(line, "wifi")) wifi_print_password();
        else if (!strcmp(line, "wifi reset")) { if (logic_busy()) printf("not now\n"); else wifi_reset(); }
        else if (line[0]) printf("commands: status, wifi, wifi reset\n");
    }
}

void app_main(void)
{
    ESP_LOGI("main", "Static test stand logger " VERSION_STRING);
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        e = nvs_flash_init();
    }
    ESP_ERROR_CHECK(e);
    indicator_start();
    store_init();
    settings_init();

    /* Sampling and the RLC first: after a crash during a test every second counts */
    ESP_ERROR_CHECK(sampler_start());
    vTaskDelay(pdMS_TO_TICKS(50)); /* the sampler installs the interrupt service */
    inputs_init();
    logic_start();
    clock_init();
    store_start();
    wifi_start();
    web_start();
    xTaskCreatePinnedToCore(console, "console", 6144, NULL, 2, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(2200)); /* until every check has a value */
    logic_booted();
}
