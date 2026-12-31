#pragma once
/* Pins of carrier board revision N (FSD 3.5) */
#define PIN_BOOT      0
#define PIN_VBAT      1  /* ADC1 channel 0 */
#define PIN_TC_CS     2
#define PIN_TRIG      4  /* optocouplers: LOW = signal present */
#define PIN_ARM       5
#define PIN_IGN       6
#define PIN_RTC_1HZ   7
#define PIN_I2C_SDA   8
#define PIN_I2C_SCL   9
#define PIN_SD_CS     10
#define PIN_SD_MOSI   11
#define PIN_SD_CLK    12
#define PIN_SD_MISO   13
#define PIN_ADC_RST   14
#define PIN_ADC_MOSI  15
#define PIN_ADC_SCLK  16
#define PIN_ADC_MISO  17
#define PIN_ADC_CS    18
#define PIN_ADC_DRDY  21
#define PIN_BW1       39 /* 39-42: HIGH = broken */
#define PIN_BUZZER    47 /* HIGH = sound (active buzzer behind a transistor) */
#define PIN_LED_R     3   /* status LED, common cathode: HIGH = on. 3, 45 and 46 are read at reset; the LED can only pull them low, which is what a normal start needs */
#define PIN_LED_G     46
#define PIN_LED_B     45
#define PIN_RGB_LED   48  /* built-in WS2812 of many boards, shows the same colour */

#define VBAT_DIVIDER  4.3f /* 33k / 10k */

/* Buffers in PSRAM, 16 bytes per ms */
#define LIVE_FRAMES   32768                   /* ring: 5 s before the start, and 32 s for a slow card */
#define PRE_FRAMES    5000
#define REC_FRAMES    (320 * 1000)            /* the complete recording up to max_record_s */
#define HARD_MAX_MS   (15 * 60 * 1000)

/* Tasks. Core 1 is for sampling only */
#define PRIO_SAMPLER  (configMAX_PRIORITIES - 2)
#define PRIO_LOGIC    12
#define PRIO_STORE    8
#define PRIO_HTTP     5
#define PRIO_LOW      4
