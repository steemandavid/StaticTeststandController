#include "wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mdns.h"
#include "nvs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "wifi";
#define AP_CHANNEL 6
#define NETS 3
#define RETRIES 3

typedef struct { char ssid[33], pass[65]; } net_t;
static net_t s_ap, s_net[NETS];
static esp_netif_t *s_sta_if;
static volatile bool s_hold, s_joined, s_search;
static volatile int s_tries;
static int s_current = -1;
static char s_ip[16];

static void load(void)
{
    nvs_handle_t h;
    size_t n;
    if (nvs_open("wifi", NVS_READONLY, &h) == ESP_OK) {
        n = sizeof(s_ap); if (nvs_get_blob(h, "ap", &s_ap, &n) != ESP_OK || n != sizeof(s_ap)) memset(&s_ap, 0, sizeof(s_ap));
        n = sizeof(s_net); if (nvs_get_blob(h, "nets", s_net, &n) != ESP_OK || n != sizeof(s_net)) memset(s_net, 0, sizeof(s_net));
        nvs_close(h);
    }
}
static bool save(const net_t *ap, const net_t *nets)
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = nvs_set_blob(h, "ap", ap, sizeof(*ap)) == ESP_OK && nvs_set_blob(h, "nets", nets, sizeof(net_t) * NETS) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}

/* Every device makes its own password: this source code is public */
static void make_ap(net_t *ap)
{
    uint8_t m[6];
    esp_read_mac(m, ESP_MAC_WIFI_SOFTAP);
    snprintf(ap->ssid, sizeof(ap->ssid), "TestStand-%02X%02X", m[4], m[5]);
    static const char C[] = "abcdefghjkmnpqrstuvwxyz23456789";
    for (int i = 0; i < 10; i++) ap->pass[i] = C[esp_random() % (sizeof(C) - 1)];
    ap->pass[10] = 0;
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_joined = false;
        s_ip[0] = 0;
        /* A few tries, then stop: searching interrupts the access point */
        if (s_current >= 0 && !s_hold && s_tries++ < RETRIES) esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&e->ip_info.ip));
        s_joined = true;
        s_tries = 0;
        ESP_LOGI(TAG, "joined a known network, channel %d", wifi_channel());
    }
}

static void do_search(void)
{
    static wifi_ap_record_t found[24];
    uint16_t n = 24;
    s_current = -1;
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(200));
    wifi_scan_config_t sc = {.scan_time.active = {.min = 60, .max = 120}};
    if (esp_wifi_scan_start(&sc, true) != ESP_OK || esp_wifi_scan_get_ap_records(&n, found) != ESP_OK) return;
    for (int i = 0; i < n && !s_hold; i++) { /* the strongest first */
        for (int k = 0; k < NETS; k++) {
            if (!s_net[k].ssid[0] || strcmp((char *)found[i].ssid, s_net[k].ssid)) continue;
            wifi_config_t c = {0};
            memcpy(c.sta.ssid, s_net[k].ssid, strnlen(s_net[k].ssid, 32));
            memcpy(c.sta.password, s_net[k].pass, strnlen(s_net[k].pass, 64));
            c.sta.channel = found[i].primary;
            s_current = k;
            s_tries = 0;
            esp_wifi_set_config(WIFI_IF_STA, &c);
            esp_wifi_connect();
            return;
        }
    }
    ESP_LOGI(TAG, "no known network in range");
}

static void task(void *arg)
{
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(250));
        if (s_search && !s_hold) { s_search = false; do_search(); }
    }
}

void wifi_start(void)
{
    load();
    if (!s_ap.ssid[0]) { make_ap(&s_ap); save(&s_ap, s_net); }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();
    s_sta_if = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(s_sta_if, "teststand");
    wifi_init_config_t ic = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&ic));
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);

    bool known = false;
    for (int i = 0; i < NETS; i++) known |= s_net[i].ssid[0] != 0;
    wifi_config_t c = {.ap = {.channel = AP_CHANNEL, .max_connection = 6, .authmode = WIFI_AUTH_WPA2_PSK}};
    c.ap.ssid_len = strnlen(s_ap.ssid, 32);
    memcpy(c.ap.ssid, s_ap.ssid, c.ap.ssid_len);
    strlcpy((char *)c.ap.password, s_ap.pass, sizeof(c.ap.password));
    esp_wifi_set_mode(known ? WIFI_MODE_APSTA : WIFI_MODE_AP);
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &c));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);
    ESP_LOGI(TAG, "access point %s, http://192.168.4.1", s_ap.ssid);

    if (mdns_init() == ESP_OK) {
        mdns_hostname_set("teststand");
        mdns_service_add("Test stand logger", "_http", "_tcp", 80, NULL, 0);
    }
    if (known) {
        esp_sntp_config_t sn = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org"); /* then every hour, see sdkconfig */
        esp_netif_sntp_init(&sn);
        s_search = true;
        xTaskCreatePinnedToCore(task, "wifi_join", 4096, NULL, 3, NULL, 0);
    }
}

void wifi_print_password(void) { printf("Access point: %s\nPassword: %s\n", s_ap.ssid, s_ap.pass); fflush(stdout); }
void wifi_reset(void)
{
    net_t none[NETS] = {0};
    make_ap(&s_ap);
    save(&s_ap, none);
    ESP_LOGW(TAG, "Wi-Fi settings reset");
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}
void wifi_hold(bool on) { s_hold = on; }
bool wifi_search(void)
{
    if (s_hold || s_joined) return false;
    for (int i = 0; i < NETS; i++) if (s_net[i].ssid[0]) return s_search = true;
    return false;
}
bool wifi_joined(void) { return s_joined; }
int wifi_channel(void)
{
    uint8_t ch = 0; wifi_second_chan_t s;
    return esp_wifi_get_channel(&ch, &s) == ESP_OK ? ch : 0;
}
bool wifi_check_password(const char *p)
{
    char a[65] = {0};
    strlcpy(a, p, sizeof(a));
    uint8_t d = 0;
    for (int i = 0; i < 65; i++) d |= a[i] ^ s_ap.pass[i]; /* same time for every wrong password */
    return d == 0 && s_ap.pass[0];
}

cJSON *wifi_to_json(void)
{
    cJSON *j = cJSON_CreateObject();
    cJSON_AddStringToObject(j, "ap", s_ap.ssid);
    cJSON *a = cJSON_AddArrayToObject(j, "nets");
    for (int i = 0; i < NETS; i++) cJSON_AddItemToArray(a, cJSON_CreateString(s_net[i].ssid));
    cJSON_AddStringToObject(j, "ip", s_ip);
    cJSON_AddNumberToObject(j, "channel", wifi_channel());
    return j;
}

/* {ap, ap_pass, nets:[{ssid, pass}]}: an empty password keeps the present one if the name is the same */
const char *wifi_from_json(const cJSON *j)
{
    net_t ap = s_ap, nets[NETS] = {0};
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, "ap");
    if (cJSON_IsString(v)) {
        if (!v->valuestring[0] || strlen(v->valuestring) > 32) return "network name must be 1 to 32 characters";
        strlcpy(ap.ssid, v->valuestring, sizeof(ap.ssid));
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "ap_pass");
    if (cJSON_IsString(v) && v->valuestring[0]) {
        size_t n = strlen(v->valuestring);
        if (n < 8 || n > 63) return "password must be 8 to 63 characters";
        memset(ap.pass, 0, sizeof(ap.pass));
        strlcpy(ap.pass, v->valuestring, sizeof(ap.pass));
    }
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(j, "nets"), *e;
    if (!cJSON_IsArray(a)) memcpy(nets, s_net, sizeof(nets));
    int k = 0;
    cJSON_ArrayForEach(e, a) {
        const cJSON *s = cJSON_GetObjectItemCaseSensitive(e, "ssid"), *p = cJSON_GetObjectItemCaseSensitive(e, "pass");
        if (!cJSON_IsString(s) || !s->valuestring[0]) continue;
        if (k == NETS) return "at most 3 networks";
        if (strlen(s->valuestring) > 32 || (cJSON_IsString(p) && strlen(p->valuestring) > 63)) return "network name or password too long";
        strlcpy(nets[k].ssid, s->valuestring, sizeof(nets[k].ssid));
        if (cJSON_IsString(p) && p->valuestring[0]) strlcpy(nets[k].pass, p->valuestring, sizeof(nets[k].pass));
        else for (int i = 0; i < NETS; i++) if (!strcmp(s_net[i].ssid, nets[k].ssid)) memcpy(nets[k].pass, s_net[i].pass, 65);
        k++;
    }
    return save(&ap, nets) ? NULL : "could not save";
}
