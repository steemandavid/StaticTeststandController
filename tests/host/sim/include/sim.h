#pragma once
/* Just enough of ESP-IDF to run logic.c, store.c and settings.c on a PC. Tasks are coroutines, time is simulated */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL (-1)
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_TIMEOUT 0x107
#define ESP_ERR_INVALID_RESPONSE 0x108
#define ESP_ERROR_CHECK(x) do { if ((x) != ESP_OK) { printf("ESP_ERROR_CHECK %s:%d\n", __FILE__, __LINE__); abort(); } } while (0)
static inline const char *esp_err_to_name(int e) { return e ? "error" : "ok"; }
int64_t esp_timer_get_time(void);
extern bool sim_verbose;
#define SIM_LOG(t, f, ...) do { if (sim_verbose) printf("  %8.2f %s: " f "\n", esp_timer_get_time() / 1e6, t, ##__VA_ARGS__); } while (0)
#define ESP_LOGI SIM_LOG
#define ESP_LOGW SIM_LOG
#define ESP_LOGE SIM_LOG
#define ESP_LOG_NONE 0
#define esp_log_level_set(a, b)

/* FreeRTOS, 1 tick = 1 ms */
typedef uint32_t TickType_t;
typedef int BaseType_t;
typedef void *TaskHandle_t;
#define pdMS_TO_TICKS(x) (x)
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define portMAX_DELAY UINT32_MAX
#define configMAX_PRIORITIES 25
void vTaskDelay(uint32_t ms);
static inline TickType_t xTaskGetTickCount(void) { return esp_timer_get_time() / 1000; }
static inline void vTaskDelayUntil(TickType_t *w, uint32_t n) { *w += n; int32_t d = *w - xTaskGetTickCount(); vTaskDelay(d > 0 ? d : 0); }
int xTaskCreatePinnedToCore(void (*f)(void *), const char *n, int stack, void *arg, int prio, TaskHandle_t *h, int core);
typedef struct { int n; } *SemaphoreHandle_t;
static inline SemaphoreHandle_t xSemaphoreCreateMutex(void) { return calloc(1, sizeof(int)); }
#define xSemaphoreCreateRecursiveMutex xSemaphoreCreateMutex
void *sim_self(void);
int sim_take(SemaphoreHandle_t s, uint32_t ms, bool rec);
void sim_give(SemaphoreHandle_t s);
#define xSemaphoreTake(s, t) sim_take(s, t, false)
#define xSemaphoreGive(s) sim_give(s)
#define xSemaphoreTakeRecursive(s, t) sim_take(s, t, true)
#define xSemaphoreGiveRecursive(s) sim_give(s)
#define esp_task_wdt_add(x)
#define esp_task_wdt_reset()

#define MALLOC_CAP_SPIRAM 0
#define MALLOC_CAP_DMA 0
#define heap_caps_malloc(n, c) malloc(n)
#define heap_caps_calloc(n, s, c) calloc(n, s)
#define heap_caps_get_free_size(c) 0
#define DMA_ATTR
static inline void esp_fill_random(void *p, size_t n) { uint8_t *b = p; while (n--) *b++ = rand(); }

/* SD card and internal flash */
typedef struct { bool format_if_mount_failed; int max_files; size_t allocation_unit_size; } esp_vfs_fat_mount_config_t;
typedef int wl_handle_t;
#define WL_INVALID_HANDLE (-1)
typedef struct { int x; } sdmmc_card_t;
typedef struct { int slot; } sdmmc_host_t;
typedef struct { int gpio_cs, host_id; } sdspi_device_config_t;
typedef struct { int mosi_io_num, miso_io_num, sclk_io_num, quadwp_io_num, quadhd_io_num, max_transfer_sz; } spi_bus_config_t;
#define SPI2_HOST 1
#define SPI_DMA_CH_AUTO 0
#define SDSPI_HOST_DEFAULT() {0}
#define SDSPI_DEVICE_CONFIG_DEFAULT() {0}
#define spi_bus_initialize(a, b, c) ESP_OK
#define gpio_set_pull_mode(a, b)
#define GPIO_PULLUP_ONLY 0
int esp_vfs_fat_spiflash_mount_rw_wl(const char *p, const char *l, const esp_vfs_fat_mount_config_t *c, wl_handle_t *h);
int esp_vfs_fat_sdspi_mount(const char *p, const sdmmc_host_t *h, const sdspi_device_config_t *d, const esp_vfs_fat_mount_config_t *c, sdmmc_card_t **card);
int esp_vfs_fat_sdcard_unmount(const char *p, sdmmc_card_t *c);
int esp_vfs_fat_info(const char *p, uint64_t *total, uint64_t *free_b);
int sdmmc_get_status(sdmmc_card_t *c);

/* Files below sim_root, with card trouble */
int sim_open(const char *p, int fl, ...);
ssize_t sim_write(int fd, const void *b, size_t n);
ssize_t sim_read(int fd, void *b, size_t n);
int sim_fsync(int fd);
int sim_mkdir(const char *p, int m);
int sim_stat(const char *p, struct stat *s);
int sim_unlink(const char *p);
int sim_rmdir(const char *p);
int sim_rename(const char *a, const char *b);
DIR *sim_opendir(const char *p);
FILE *sim_fopen(const char *p, const char *m);
#ifndef SIM_C
#define open(...) sim_open(__VA_ARGS__)
#define write(a, b, c) sim_write(a, b, c)
#define read(a, b, c) sim_read(a, b, c)
#define fsync(a) sim_fsync(a)
#define mkdir(a, b) sim_mkdir(a, b)
#define stat(a, b) sim_stat(a, b)
#define unlink(a) sim_unlink(a)
#define rmdir(a) sim_rmdir(a)
#define rename(a, b) sim_rename(a, b)
#define opendir(a) sim_opendir(a)
#define fopen(a, b) sim_fopen(a, b)
#endif
