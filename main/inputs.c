#include "inputs.h"
#include "config.h"
#include "driver/gpio.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

static const uint8_t PINS[IN_COUNT] = {PIN_ARM, PIN_TRIG, PIN_IGN, PIN_BW1, PIN_BW1 + 1, PIN_BW1 + 2, PIN_BW1 + 3};
static QueueHandle_t s_q;
static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;

static void IRAM_ATTR isr(void *arg)
{
    edge_t e = {.us = esp_timer_get_time(), .input = (uint8_t)(uint32_t)arg};
    BaseType_t w = pdFALSE;
    if (e.input >= IN_BW1) gpio_intr_disable(PINS[e.input]); /* a wire flapping in the flame must not flood the processor */
    xQueueSendFromISR(s_q, &e, &w);
    portYIELD_FROM_ISR(w);
}

/* After sampler_start: that installs the interrupt service */
void inputs_init(void)
{
    s_q = xQueueCreate(64, sizeof(edge_t));
    for (int i = 0; i < IN_COUNT; i++) {
        gpio_config_t c = {.pin_bit_mask = BIT64(PINS[i]), .mode = GPIO_MODE_INPUT, .pull_up_en = 1,
                           .intr_type = i >= IN_BW1 ? GPIO_INTR_POSEDGE : GPIO_INTR_NEGEDGE};
        gpio_config(&c);
        gpio_isr_handler_add(PINS[i], isr, (void *)(uint32_t)i);
    }
    gpio_config_t c = {.pin_bit_mask = BIT64(PIN_RTC_1HZ) | BIT64(PIN_BOOT), .mode = GPIO_MODE_INPUT, .pull_up_en = 1};
    gpio_config(&c);

    adc_oneshot_unit_init_cfg_t u = {.unit_id = ADC_UNIT_1};
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&u, &s_adc));
    adc_oneshot_chan_cfg_t ch = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12};
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, ADC_CHANNEL_0, &ch));
    adc_cali_curve_fitting_config_t cal = {.unit_id = ADC_UNIT_1, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12};
    if (adc_cali_create_scheme_curve_fitting(&cal, &s_cali) != ESP_OK) s_cali = NULL;
}

bool inputs_edge(edge_t *e) { return xQueueReceive(s_q, e, 0); }
void inputs_rearm(void) { for (int i = IN_BW1; i < IN_COUNT; i++) gpio_intr_enable(PINS[i]); }

float battery_read(void)
{
    int sum = 0;
    for (int i = 0; i < 16; i++) {
        int raw = 0, mv = 0;
        adc_oneshot_read(s_adc, ADC_CHANNEL_0, &raw);
        if (!s_cali || adc_cali_raw_to_voltage(s_cali, raw, &mv) != ESP_OK) mv = raw * 3100 / 4095;
        sum += mv;
    }
    return sum / 16 / 1000.0f * VBAT_DIVIDER;
}
