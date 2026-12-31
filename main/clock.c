#include "clock.h"
#include "config.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

static const char *TAG = "clock";
#define MIN_VALID 1766000000LL /* December 2025: anything older is a clock that was never set */

static i2c_master_dev_handle_t s_dev;
static bool s_rtc, s_valid;
static volatile bool s_locked, s_write_rtc;
static clock_source_t s_src;
static int64_t s_set;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static uint8_t bcd(int v) { return v / 10 << 4 | v % 10; }
static int dec(uint8_t v) { return (v >> 4) * 10 + (v & 15); }
static esp_err_t rd(uint8_t reg, uint8_t *d, int n) { return i2c_master_transmit_receive(s_dev, &reg, 1, d, n, 50); }
static esp_err_t wr(const uint8_t *d, int n) { return i2c_master_transmit(s_dev, d, n, 50); }

static int64_t days(int y, int m, int d) /* since 1970, proleptic Gregorian */
{
    y -= m <= 2;
    int era = y / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097LL + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

/* The seconds change on the falling edge of the 1 Hz output */
static bool wait_second(void)
{
    int64_t end = esp_timer_get_time() + 1200000;
    int prev = gpio_get_level(PIN_RTC_1HZ);
    while (esp_timer_get_time() < end) {
        int v = gpio_get_level(PIN_RTC_1HZ);
        if (prev && !v) return true;
        prev = v;
        vTaskDelay(1);
    }
    return false;
}

static bool rtc_read(int64_t *unix_s)
{
    uint8_t r[7], st;
    if (rd(0x0F, &st, 1) != ESP_OK || (st & 0x80)) return false; /* the oscillator stopped: time lost */
    bool edge = wait_second();
    if (rd(0, r, 7) != ESP_OK) return false;
    if (!edge) ESP_LOGW(TAG, "no 1 Hz signal from the clock");
    *unix_s = days(2000 + dec(r[6]), dec(r[5] & 0x1F), dec(r[4] & 0x3F)) * 86400 + dec(r[2] & 0x3F) * 3600 + dec(r[1] & 0x7F) * 60 + dec(r[0] & 0x7F);
    return *unix_s > MIN_VALID;
}

static bool rtc_write(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    int ms = 1000 - tv.tv_usec / 1000;  /* write exactly on a second change */
    vTaskDelay(pdMS_TO_TICKS(ms));
    gettimeofday(&tv, NULL);
    if (tv.tv_usec > 900000) { vTaskDelay(pdMS_TO_TICKS((1000000 - tv.tv_usec) / 1000 + 1)); gettimeofday(&tv, NULL); }
    struct tm t;
    gmtime_r(&tv.tv_sec, &t);
    const uint8_t d[] = {0, bcd(t.tm_sec), bcd(t.tm_min), bcd(t.tm_hour), t.tm_wday + 1, bcd(t.tm_mday), bcd(t.tm_mon + 1), bcd(t.tm_year % 100)};
    const uint8_t s[] = {0x0F, 0x00};
    return wr(d, sizeof(d)) == ESP_OK && wr(s, 2) == ESP_OK;
}

static void remember(void)
{
    nvs_handle_t h;
    if (nvs_open("clock", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_i64(h, "set", s_set);
    nvs_set_u8(h, "src", s_src);
    nvs_commit(h);
    nvs_close(h);
}

static void task(void *arg)
{
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(200));
        if (!s_write_rtc || s_locked) continue;
        s_write_rtc = false;
        if (s_rtc) ESP_LOGI(TAG, "RTC set: %s", rtc_write() ? "ok" : "FAILED");
        remember();
    }
}

void clock_init(void)
{
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t b = {.i2c_port = I2C_NUM_0, .sda_io_num = PIN_I2C_SDA, .scl_io_num = PIN_I2C_SCL,
                                 .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true};
    ESP_ERROR_CHECK(i2c_new_master_bus(&b, &bus));
    i2c_device_config_t d = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x68, .scl_speed_hz = 100000};
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &d, &s_dev));

    nvs_handle_t h;
    uint8_t src = 0;
    if (nvs_open("clock", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_i64(h, "set", &s_set);
        nvs_get_u8(h, "src", &src);
        nvs_close(h);
        s_src = src <= CLOCK_NTP ? src : 0;
    }
    const uint8_t ctl[] = {0x0E, 0x00}; /* oscillator on, 1 Hz on the INT/SQW pin */
    s_rtc = wr(ctl, 2) == ESP_OK;
    int64_t t;
    if (s_rtc && rtc_read(&t)) {
        struct timeval tv = {.tv_sec = t};
        settimeofday(&tv, NULL);
        s_valid = true;
    }
    ESP_LOGI(TAG, "DS3231 %s, time %s", s_rtc ? "ok" : "NOT FOUND", s_valid ? "valid" : "NOT VALID");
    xTaskCreatePinnedToCore(task, "clock", 3072, NULL, PRIO_LOW, NULL, 0);
}

void clock_lock(bool on) { s_locked = on; }
int64_t clock_now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

bool clock_offer(int64_t ms, clock_source_t src)
{
    int64_t now = clock_now_ms();
    if (s_locked || ms / 1000 < MIN_VALID) return false;
    if (src == CLOCK_LAPTOP && s_valid) {
        if (s_src == CLOCK_NTP && now / 1000 - s_set < 86400) return true; /* NTP is better */
        if (llabs(now - ms) <= 1000) {
            if (now / 1000 - s_set < 3600) return true;
            ms = now; /* right already: only record that it was checked */
        }
    }
    struct timeval tv = {.tv_sec = ms / 1000, .tv_usec = ms % 1000 * 1000};
    portENTER_CRITICAL(&s_mux);
    s_src = src;
    s_set = ms / 1000;
    s_valid = true;
    portEXIT_CRITICAL(&s_mux);
    settimeofday(&tv, NULL);
    s_write_rtc = true;
    return true;
}

/* Called by SNTP instead of its own version */
void sntp_sync_time(struct timeval *tv) { clock_offer((int64_t)tv->tv_sec * 1000 + tv->tv_usec / 1000, CLOCK_NTP); }

bool clock_valid(void) { return s_valid; }
bool clock_has_rtc(void) { return s_rtc; }
bool clock_recent(void) { return s_valid && s_set && clock_now_ms() / 1000 - s_set < 30 * 86400; }
void clock_last_set(clock_source_t *src, int64_t *t)
{
    portENTER_CRITICAL(&s_mux);
    *src = s_src;
    *t = s_set;
    portEXIT_CRITICAL(&s_mux);
}
void clock_iso(int64_t ms, char *out, size_t size)
{
    time_t t = ms / 1000;
    struct tm tm;
    char z[8];
    localtime_r(&t, &tm);
    strftime(z, sizeof(z), "%z", &tm);
    size_t n = strftime(out, size, "%Y-%m-%dT%H:%M:%S", &tm);
    snprintf(out + n, size - n, "%.3s:%s", z, z + 3);
}
void clock_folder(int64_t ms, char *out, size_t size)
{
    time_t t = ms / 1000;
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(out, size, "%Y-%m-%d_%H-%M-%S", &tm);
}
const char *clock_source_text(clock_source_t s)
{
    static const char *const n[] = {"never set", "RTC", "laptop or phone", "NTP"};
    return n[s];
}
