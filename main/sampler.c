#include "sampler.h"
#include "config.h"
#include "driver/gpio.h"
#include "driver/gptimer.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <string.h>

static const char *TAG = "sampler";

/* ADS1256, crystal 7.68 MHz: SCLK at most 1.92 MHz */
#define ADC_HZ      1900000
#define CMD_WAKEUP  0x00
#define CMD_RDATA   0x01
#define CMD_SDATAC  0x0F
#define CMD_RREG    0x10
#define CMD_WREG    0x50
#define CMD_SELFCAL 0xF0
#define CMD_SYNC    0xFC
#define REG_STATUS  0
#define REG_MUX     1
#define REG_DRATE   3
#define REG_FSC0    8
#define STATUS_BUFEN 0x02
#define PGA_1       0x00
#define PGA_64      0x06
/* 30 kSPS: 0.21 ms to settle after a channel change, so three channels fit in 1 ms with time left for the
 * thermocouple. At 15 kSPS (0.25 ms) nothing would be left. */
#define DRATE       0xF0
#define MUX_THRUST  0x01 /* AIN0 - AIN1 */
#define MUX_PRES    0x28 /* AIN2 - AINCOM */
#define MUX_EXC     0x38
#define MUX_SP      0x08
#define MUX_SN      0x18
#define MUX_SHORT   0x88 /* AINCOM - AINCOM */

#define BIT_TICK 1
#define BIT_DRDY 2

static spi_device_handle_t s_adc, s_tc;
static TaskHandle_t s_task;
static frame_t *s_ring;
static _Atomic uint32_t s_head, s_good;
static _Atomic uint8_t s_rlc;
static _Atomic bool s_expect_tc;
static _Atomic int s_tc_state = TC_NO_CHIP;
static _Atomic int32_t s_over = INT32_MAX, s_plimit = INT32_MAX;
static _Atomic bool s_over_below;
static int64_t s_base_us;
static _Atomic uint32_t s_tick;
static float s_g1_gain = 1;     /* corrects readings at gain 1; the chip holds the calibration of gain 64 */
static int32_t s_g1_offset;

/* ---- interrupts ---- */
static void IRAM_ATTR drdy_isr(void *arg)
{
    BaseType_t w = pdFALSE;
    if (s_task) xTaskNotifyFromISR(s_task, BIT_DRDY, eSetBits, &w);
    portYIELD_FROM_ISR(w);
}
static bool IRAM_ATTR tick_isr(gptimer_handle_t t, const gptimer_alarm_event_data_t *e, void *arg)
{
    BaseType_t w = pdFALSE;
    /* From the clock, not counted: ticks merge while the flash is written */
    atomic_store(&s_tick, (uint32_t)((esp_timer_get_time() - s_base_us + 200) / FRAME_US));
    xTaskNotifyFromISR(s_task, BIT_TICK, eSetBits, &w);
    return w == pdTRUE;
}

/* ---- ADS1256 ---- */
static void xfer(spi_device_handle_t dev, const uint8_t *tx, uint8_t *rx, int n)
{
    spi_transaction_t t = {.length = 8 * n, .tx_buffer = tx, .rx_buffer = rx};
    spi_device_polling_transmit(dev, &t);
}
static void cs(bool on) { gpio_set_level(PIN_ADC_CS, !on); }

static bool wait_bit(uint32_t bit, int ms)
{
    /* Look at the bit itself: waiting for one bit also consumes the wake-up of the other */
    TickType_t end = xTaskGetTickCount() + pdMS_TO_TICKS(ms) + 1;
    while (!(ulTaskNotifyValueClear(NULL, bit) & bit)) {
        TickType_t now = xTaskGetTickCount();
        if ((int32_t)(end - now) <= 0) return false;
        xTaskNotifyWait(0, 0, NULL, end - now);
    }
    return true;
}

static void slot_start(uint8_t mux, uint8_t adcon)
{
    const uint8_t w[] = {CMD_WREG | REG_MUX, 1, mux, adcon, CMD_SYNC};
    const uint8_t go = CMD_WAKEUP;
    xfer(s_adc, w, NULL, sizeof(w));
    esp_rom_delay_us(4);                    /* t11 = 24 clocks */
    ulTaskNotifyValueClear(NULL, BIT_DRDY); /* a stale edge must not end the new conversion */
    xfer(s_adc, &go, NULL, 1);
}
static int32_t slot_read(void)
{
    const uint8_t c = CMD_RDATA;
    uint8_t zero[3] = {0}, r[3];
    xfer(s_adc, &c, NULL, 1);
    esp_rom_delay_us(7);                    /* t6 = 50 clocks */
    xfer(s_adc, zero, r, 3);
    return (int32_t)((uint32_t)r[0] << 24 | (uint32_t)r[1] << 16 | (uint32_t)r[2] << 8) >> 8;
}
static void read_regs(uint8_t reg, uint8_t *out, int n)
{
    const uint8_t c[] = {CMD_RREG | reg, n - 1};
    uint8_t zero[4] = {0};
    xfer(s_adc, c, NULL, 2);
    esp_rom_delay_us(7);
    xfer(s_adc, zero, out, n);
}
static bool single(uint8_t mux, uint8_t adcon, int32_t *v)
{
    slot_start(mux, adcon);
    if (!wait_bit(BIT_DRDY, 3)) return false;
    *v = slot_read();
    return true;
}
static bool selfcal(uint8_t pga, uint32_t *fsc)
{
    const uint8_t w[] = {CMD_WREG | REG_MUX, 1, MUX_THRUST, pga}, c = CMD_SELFCAL;
    uint8_t f[3];
    xfer(s_adc, w, NULL, sizeof(w));
    esp_rom_delay_us(4);
    ulTaskNotifyValueClear(NULL, BIT_DRDY);
    xfer(s_adc, &c, NULL, 1);
    if (!wait_bit(BIT_DRDY, 10)) return false;
    read_regs(REG_FSC0, f, 3);
    *fsc = f[0] | f[1] << 8 | (uint32_t)f[2] << 16;
    return *fsc != 0 && *fsc != 0xFFFFFF;
}

/* About 10 ms. The caller holds the bus */
static bool adc_init(void)
{
    gpio_set_level(PIN_ADC_RST, 0);
    esp_rom_delay_us(50);
    gpio_set_level(PIN_ADC_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(3));
    const uint8_t stop = CMD_SDATAC;
    xfer(s_adc, &stop, NULL, 1);
    const uint8_t w[] = {CMD_WREG | REG_STATUS, 3, STATUS_BUFEN, MUX_THRUST, PGA_64, DRATE};
    xfer(s_adc, w, NULL, sizeof(w));
    esp_rom_delay_us(4);
    uint8_t r[4];
    read_regs(REG_STATUS, r, 4);
    if ((r[0] & 0x0E) != STATUS_BUFEN || r[1] != MUX_THRUST || (r[2] & 0x7F) != PGA_64 || r[3] != DRATE) return false;
    /* Changing the gain needs another calibration, but loading it takes too long in every slot. So the chip keeps
     * that of gain 64, and gain 1 is corrected here: gain from the full-scale registers, offset by measuring 0 V. */
    uint32_t f1, f64;
    if (!selfcal(PGA_1, &f1) || !selfcal(PGA_64, &f64)) return false;
    int64_t sum = 0;
    for (int i = 0; i < 16; i++) {
        int32_t v;
        if (!single(MUX_SHORT, PGA_1, &v)) return false;
        sum += v;
    }
    s_g1_offset = sum / 16;
    s_g1_gain = (float)f1 / f64;
    return true;
}

static int32_t fix_gain1(int32_t v)
{
    float f = (v - s_g1_offset) * s_g1_gain;
    return f > 8388607.f ? 8388607 : f < -8388608.f ? -8388608 : (int32_t)f;
}

/* ---- thermocouple ---- */
static int16_t tc_read(void)
{
    uint8_t zero[4] = {0}, r[4];
    xfer(s_tc, zero, r, 4);
    uint32_t v = (uint32_t)r[0] << 24 | r[1] << 16 | r[2] << 8 | r[3];
    if (v == 0 || v == UINT32_MAX || (v & 0x00020008)) { atomic_store(&s_tc_state, TC_NO_CHIP); return NO_TEMP; }
    if (v & 0x00010000) { atomic_store(&s_tc_state, v & 6 ? TC_SHORT : TC_OPEN); return NO_TEMP; }
    atomic_store(&s_tc_state, TC_OK);
    return (int16_t)((int32_t)v >> 18);
}

static uint8_t digital(void)
{
    uint8_t d = atomic_load(&s_rlc);
    for (int i = 0; i < 4; i++) if (gpio_get_level(PIN_BW1 + i)) d |= 1 << i;
    if (!gpio_get_level(PIN_TRIG)) d |= DIG_TRIG;
    if (!gpio_get_level(PIN_IGN)) d |= DIG_IGN;
    return d;
}

static void task(void *arg)
{
    /* Interrupts are handled by the core that installs them: this one */
    gptimer_handle_t timer;
    gptimer_config_t tc = {.clk_src = GPTIMER_CLK_SRC_XTAL, .direction = GPTIMER_COUNT_UP, .resolution_hz = 1000000};
    ESP_ERROR_CHECK(gptimer_new_timer(&tc, &timer));
    gptimer_event_callbacks_t cb = {.on_alarm = tick_isr};
    ESP_ERROR_CHECK(gptimer_register_event_callbacks(timer, &cb, NULL));
    gptimer_alarm_config_t al = {.alarm_count = FRAME_US, .flags.auto_reload_on_alarm = true};
    ESP_ERROR_CHECK(gptimer_set_alarm_action(timer, &al));
    ESP_ERROR_CHECK(gptimer_enable(timer));
    ESP_ERROR_CHECK(gpio_install_isr_service(ESP_INTR_FLAG_IRAM | ESP_INTR_FLAG_LEVEL3));
    ESP_ERROR_CHECK(gpio_isr_handler_add(PIN_ADC_DRDY, drdy_isr, NULL));

    spi_device_acquire_bus(s_adc, portMAX_DELAY);
    cs(true);
    bool ok = adc_init();
    ESP_LOGI(TAG, "ADS1256 %s, gain 1: offset %ld, factor %.5f", ok ? "ok" : "DOES NOT ANSWER", (long)s_g1_offset, s_g1_gain);
    esp_task_wdt_add(NULL);

    s_base_us = esp_timer_get_time();
    ESP_ERROR_CHECK(gptimer_start(timer));

    uint32_t last = 0, bad = 0, retry_at = 0;
    int16_t temp = NO_TEMP;
    int32_t thrust = 0, pres = 0, slow = 0;
    bool was_reset = !ok;
    for (;;) {
        if (!wait_bit(BIT_TICK, 100)) continue;
        uint32_t seq = atomic_load(&s_tick);
        if (seq <= last) continue;
        uint32_t head = atomic_load_explicit(&s_head, memory_order_relaxed);
        frame_t f = {.seq = seq, .digital = digital()};
        if (seq != last + 1) f.flags |= FLAG_LOST;
        last = seq;

        bool good = false;
        if (ok) {
            slow_ch_t ch = slow_channel(seq);
            slot_start(MUX_THRUST, PGA_64);
            if (wait_bit(BIT_DRDY, 1)) {
                slot_start(MUX_PRES, PGA_1);
                int32_t t = slot_read();
                if (wait_bit(BIT_DRDY, 1)) {
                    slot_start(ch == SLOW_SP ? MUX_SP : ch == SLOW_SN ? MUX_SN : MUX_EXC, PGA_1);
                    int32_t p = slot_read();
                    if (wait_bit(BIT_DRDY, 1)) {
                        slow = fix_gain1(slot_read());
                        thrust = t;
                        pres = fix_gain1(p);
                        good = true;
                    }
                }
            }
            bad = good ? 0 : bad + 1;
            if (bad >= 3) { ok = false; retry_at = seq; }
        }
        if (!ok && seq >= retry_at) { /* a few frames are lost here; the break wires go on */
            ok = adc_init();
            retry_at = seq + 500;
            bad = 0;
            was_reset = true;
        }
        if (!good || was_reset) f.flags |= FLAG_ADC_RESET; /* the previous value is repeated */
        if (good) { was_reset = false; atomic_fetch_add(&s_good, 1); }

        if (seq % 100 == 50 || (seq % 100 > 50 && seq % 100 < 60 && f.flags & FLAG_LOST)) {
            cs(false);
            spi_device_release_bus(s_adc);
            temp = tc_read();
            spi_device_acquire_bus(s_adc, portMAX_DELAY);
            cs(true);
        }
        int tcs = atomic_load(&s_tc_state);
        if (tcs == TC_SHORT || (tcs != TC_OK && atomic_load(&s_expect_tc))) f.flags |= FLAG_TC_FAULT;

        put24(f.thrust, thrust);
        put24(f.pres, pres);
        f.slow = slow >> 8;
        f.temp = temp;
        int32_t over = atomic_load(&s_over);
        if (atomic_load(&s_over_below) ? thrust <= over : thrust >= over) f.flags |= FLAG_OVERRANGE;
        if (pres >= atomic_load(&s_plimit)) f.flags |= FLAG_PRES_LIMIT;

        s_ring[head % LIVE_FRAMES] = f;
        atomic_store_explicit(&s_head, head + 1, memory_order_release);
        if (seq % 64 == 0) esp_task_wdt_reset();
    }
}

esp_err_t sampler_start(void)
{
    s_ring = heap_caps_calloc(LIVE_FRAMES, sizeof(frame_t), MALLOC_CAP_SPIRAM);
    if (!s_ring) return ESP_ERR_NO_MEM;

    gpio_config_t out = {.pin_bit_mask = BIT64(PIN_ADC_CS) | BIT64(PIN_ADC_RST), .mode = GPIO_MODE_OUTPUT};
    gpio_set_level(PIN_ADC_CS, 1);
    gpio_set_level(PIN_ADC_RST, 1);
    gpio_config(&out);
    gpio_config_t in = {.pin_bit_mask = BIT64(PIN_ADC_DRDY), .mode = GPIO_MODE_INPUT, .pull_up_en = 1, .intr_type = GPIO_INTR_NEGEDGE};
    gpio_config(&in);

    spi_bus_config_t bus = {.mosi_io_num = PIN_ADC_MOSI, .miso_io_num = PIN_ADC_MISO, .sclk_io_num = PIN_ADC_SCLK,
                            .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = 64, .isr_cpu_id = ESP_INTR_CPU_AFFINITY_1};
    ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_DISABLED));
    spi_device_interface_config_t a = {.mode = 1, .clock_speed_hz = ADC_HZ, .spics_io_num = -1, .queue_size = 1};
    ESP_ERROR_CHECK(spi_bus_add_device(SPI3_HOST, &a, &s_adc));
    spi_device_interface_config_t t = {.mode = 0, .clock_speed_hz = 4000000, .spics_io_num = PIN_TC_CS, .queue_size = 1};
    ESP_ERROR_CHECK(spi_bus_add_device(SPI3_HOST, &t, &s_tc));
    return xTaskCreatePinnedToCore(task, "adc", 4096, NULL, PRIO_SAMPLER, &s_task, 1) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

uint32_t sampler_head(void) { return atomic_load_explicit(&s_head, memory_order_acquire); }
uint32_t sampler_good(void) { return atomic_load(&s_good); }
bool sampler_read(uint32_t n, frame_t *out)
{
    uint32_t h = sampler_head();
    if (n >= h || h - n > LIVE_FRAMES - 100) return false;
    *out = s_ring[n % LIVE_FRAMES];
    return true;
}
int64_t sampler_seq_us(uint32_t seq) { return s_base_us + (int64_t)seq * FRAME_US; }
tc_state_t sampler_tc(void) { return atomic_load(&s_tc_state); }
void sampler_set_rlc(bool armed, bool connected) { atomic_store(&s_rlc, (armed ? DIG_ARMED : 0) | (connected ? DIG_RLC : 0)); }
void sampler_expect_tc(bool on) { atomic_store(&s_expect_tc, on); }
void sampler_set_limits(int32_t over_raw, bool over_below, int32_t pressure_raw)
{
    atomic_store(&s_over_below, over_below);
    atomic_store(&s_over, over_raw);
    atomic_store(&s_plimit, pressure_raw);
}
