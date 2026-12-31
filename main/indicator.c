#include "indicator.h"
#include "config.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "logic.h"
#include "wifi.h"

#define STEP_MS 20
static QueueHandle_t s_q;

void indicator_sound(sound_t s) { if (s_q) xQueueSend(s_q, &s, 0); }

static void task(void *arg)
{
    led_strip_handle_t led = NULL;
    led_strip_config_t sc = {.strip_gpio_num = PIN_RGB_LED, .max_leds = 1, .led_model = LED_MODEL_WS2812,
                             .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB};
    led_strip_rmt_config_t rc = {.resolution_hz = 10 * 1000 * 1000};
    if (led_strip_new_rmt_device(&sc, &rc, &led) != ESP_OK) led = NULL;

    /* A sound is a row of bits of 100 ms, the lowest first */
    static const uint16_t SOUNDS[] = {[SOUND_READY] = 0x1, [SOUND_LOST] = 0x5, [SOUND_SAVED] = 0x3FF, [SOUND_SD] = 0x15};
    uint16_t bits = 0;
    uint32_t n = 0, boot = 0, lastcol = 1u << 31;
    TickType_t wake = xTaskGetTickCount();
    for (;; n++) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(STEP_MS));
        if (n % 5 == 0) {
            sound_t s;
            if (!bits && xQueueReceive(s_q, &s, 0)) bits = SOUNDS[s];
            else if (!bits) gpio_set_level(PIN_BUZZER, 0);
            if (bits) { gpio_set_level(PIN_BUZZER, bits & 1); bits >>= 1; }
        }

        uint32_t c = 0;
        int period = 1000; /* ms, 0 = steady */
        switch (logic_state()) {
        case ST_BOOT:       c = 0x303030; period = 0; break;
        case ST_NOT_READY:  c = 0x600000; period = 2000; break;
        case ST_READY:      c = logic_has_warning() ? 0x503000 : 0x006000; break;
        case ST_RECORDING:  c = 0x000080; period = 200; break;
        case ST_FINALIZING: c = 0x400060; period = 0; break;
        case ST_CALIBRATE:  c = 0x004848; break;
        }
        /* Blinking means "the firmware runs", so it stops when sampling or logic stops */
        if (!logic_alive()) { c = 0x600000; period = 0; }
        if (period && n * STEP_MS % period >= period / 2) c = 0;
        if (led && (c != lastcol || n % 50 == 0)) {
            led_strip_set_pixel(led, 0, c >> 16, c >> 8 & 0xFF, c & 0xFF);
            led_strip_refresh(led);
            lastcol = c;
        }

        boot = gpio_get_level(PIN_BOOT) ? 0 : boot + 1;
        if (boot == 10000 / STEP_MS && !logic_busy()) { wifi_reset(); indicator_sound(SOUND_SAVED); }
    }
}

void indicator_start(void)
{
    gpio_config_t c = {.pin_bit_mask = BIT64(PIN_BUZZER), .mode = GPIO_MODE_OUTPUT};
    gpio_set_level(PIN_BUZZER, 0);
    gpio_config(&c);
    s_q = xQueueCreate(4, sizeof(sound_t));
    xTaskCreatePinnedToCore(task, "ui", 4096, NULL, PRIO_LOW, NULL, 0);
}
