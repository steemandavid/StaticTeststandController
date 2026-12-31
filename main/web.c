/* HTTP commands, downloads and one WebSocket with live data (FSD 5). There is no arm or fire command here. */
#include "web.h"
#include "clock.h"
#include "config.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "logic.h"
#include "settings.h"
#include "store.h"
#include "version.h"
#include "wifi.h"
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *TAG = "web";
extern const char index_html[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");

static httpd_handle_t s_srv;
static QueueHandle_t s_jobs;

#define SESSIONS 4
#define SESSION_US (12 * 3600 * 1000000LL)
static struct { char token[33]; int64_t until; } s_sess[SESSIONS];
static int s_wrong;
static int64_t s_closed_until;

/* ---- answers ---- */
static void cors(httpd_req_t *r)
{
    /* The page can also be opened from a disk. That is safe: commands need the token in a header, never a cookie */
    httpd_resp_set_hdr(r, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
}
static esp_err_t send_json(httpd_req_t *r, cJSON *j)
{
    char *t = j ? cJSON_PrintUnformatted(j) : NULL;
    cJSON_Delete(j);
    cors(r);
    if (!t) { httpd_resp_set_status(r, "503 Service Unavailable"); return httpd_resp_sendstr(r, "{\"error\":\"busy\"}"); }
    httpd_resp_set_type(r, "application/json");
    esp_err_t e = httpd_resp_sendstr(r, t);
    free(t);
    return e;
}
static esp_err_t answer(httpd_req_t *r, const char *status, const char *err)
{
    cJSON *j = cJSON_CreateObject();
    if (err) { httpd_resp_set_status(r, status); cJSON_AddStringToObject(j, "error", err); }
    else cJSON_AddBoolToObject(j, "ok", true);
    return send_json(r, j);
}
static esp_err_t result(httpd_req_t *r, const char *err) { return answer(r, "409 Conflict", err); }

static cJSON *body(httpd_req_t *r)
{
    if (r->content_len == 0 || r->content_len > 8192) return NULL;
    char *b = malloc(r->content_len + 1);
    size_t n = 0;
    while (b && n < r->content_len) {
        int k = httpd_req_recv(r, b + n, r->content_len - n);
        if (k <= 0) { free(b); return NULL; }
        n += k;
    }
    if (!b) return NULL;
    b[n] = 0;
    cJSON *j = cJSON_Parse(b);
    free(b);
    return j;
}
static const char *str(const cJSON *j, const char *k)
{
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, k));
    return s ? s : "";
}

/* ---- login ---- */
static bool logged_in(httpd_req_t *r)
{
    char t[40] = "";
    int64_t now = esp_timer_get_time();
    if (httpd_req_get_hdr_value_str(r, "X-Session", t, sizeof(t)) != ESP_OK || strlen(t) != 32) return false;
    for (int i = 0; i < SESSIONS; i++) if (now < s_sess[i].until && !strcmp(t, s_sess[i].token)) { s_sess[i].until = now + SESSION_US; return true; }
    return false;
}
static esp_err_t h_login(httpd_req_t *r)
{
    int64_t now = esp_timer_get_time();
    if (now < s_closed_until) return answer(r, "429 Too Many Requests", "too many wrong passwords, wait a minute");
    cJSON *j = body(r);
    bool ok = wifi_check_password(str(j, "password"));
    cJSON_Delete(j);
    if (!ok) {
        if (++s_wrong >= 5) { s_wrong = 0; s_closed_until = now + 60000000; }
        return answer(r, "401 Unauthorized", "wrong password");
    }
    s_wrong = 0;
    int k = 0;
    for (int i = 1; i < SESSIONS; i++) if (s_sess[i].until < s_sess[k].until) k = i;
    uint8_t b[16];
    esp_fill_random(b, 16);
    for (int i = 0; i < 16; i++) sprintf(s_sess[k].token + 2 * i, "%02x", b[i]);
    s_sess[k].until = now + SESSION_US;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "token", s_sess[k].token);
    return send_json(r, o);
}

/* ---- status ---- */
static cJSON *status(void)
{
    cJSON *j = cJSON_CreateObject();
    cJSON_AddStringToObject(j, "type", "status");
    cJSON_AddStringToObject(j, "version", VERSION_STRING);
    logic_add_status(j);
    store_add_status(j);
    cJSON *c = cJSON_AddObjectToObject(j, "clock");
    char t[40];
    clock_source_t src;
    int64_t set;
    clock_last_set(&src, &set);
    clock_iso(clock_now_ms(), t, sizeof(t));
    cJSON_AddBoolToObject(c, "valid", clock_valid());
    cJSON_AddStringToObject(c, "now", t);
    cJSON_AddStringToObject(c, "source", clock_source_text(src));
    if (set) { clock_iso(set * 1000, t, sizeof(t)); cJSON_AddStringToObject(c, "last_set", t); }
    cJSON_AddItemToObject(j, "wifi", wifi_to_json());
    details_t d = details_get();
    cJSON_AddItemToObject(j, "details", details_to_json(&d));
    cJSON_AddNumberToObject(j, "uptime", esp_timer_get_time() / 1000000);
    return j;
}
char *web_status_text(void)
{
    cJSON *j = status();
    char *t = cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    return t;
}
static esp_err_t h_status(httpd_req_t *r) { return send_json(r, status()); }
static esp_err_t h_settings_get(httpd_req_t *r) { settings_t s = settings_get(); return send_json(r, settings_to_json(&s)); }
static esp_err_t h_index(httpd_req_t *r)
{
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-cache");
    return httpd_resp_send(r, index_html, index_html_end - index_html - 1); /* without the NUL of EMBED_TXTFILES */
}
static esp_err_t h_options(httpd_req_t *r)
{
    cors(r);
    httpd_resp_set_hdr(r, "Access-Control-Allow-Headers", "Content-Type, X-Session");
    httpd_resp_set_hdr(r, "Access-Control-Allow-Methods", "GET, POST");
    httpd_resp_set_hdr(r, "Access-Control-Allow-Private-Network", "true");
    return httpd_resp_send(r, NULL, 0);
}

/* ---- commands ---- */
static const char *cmd_details(const cJSON *j) { details_t d = details_get(); details_from_json(&d, j); details_set(&d); return NULL; }
static const char *cmd_tare(const cJSON *j) { return logic_tare(); }
static const char *cmd_time(const cJSON *j)
{
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(j, "ms");
    return cJSON_IsNumber(m) && clock_offer(m->valuedouble, CLOCK_LAPTOP) ? NULL : "time refused";
}
static const char *cmd_settings(const cJSON *j)
{
    settings_t s = settings_get();
    const char *e = settings_from_json(&s, j);
    if (e) return e;
    if (!settings_set(&s)) return "could not save";
    logic_settings_changed();
    return NULL;
}
static const char *cmd_wifi(const cJSON *j) { return wifi_from_json(j); }
static const char *cmd_search(const cJSON *j) { return wifi_search() ? NULL : "already joined, armed, or no known networks"; }
static const char *cmd_calmode(const cJSON *j) { return logic_calibrate(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "on"))); }

/* {kind: "thrust"|"pressure", points: [[raw, value], ...]} in N or bar, or {kind: "pressure", nominal: true} */
static const char *cmd_cal(const cJSON *j)
{
    const char *kind = str(j, "kind");
    bool thrust = !strcmp(kind, "thrust"), nominal = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "nominal"));
    if (!thrust && strcmp(kind, "pressure")) return "kind must be thrust or pressure";
    settings_t s = settings_get();
    double zero, scale, err = 0;
    const cJSON *pts = cJSON_GetObjectItemCaseSensitive(j, "points");
    if (nominal) {
        if (thrust) return "only for pressure";
        zero = V_TO_CODE(0.004 * SHUNT_OHM, 1);
        scale = s.pressure_range_bar / (V_TO_CODE(0.020 * SHUNT_OHM, 1) - zero);
    } else {
        double raw[20], val[20];
        int n = cJSON_GetArraySize(pts);
        if (n < (thrust ? 4 : 3) || n > 20) return thrust ? "zero and at least 3 weights are needed" : "zero and at least 2 pressures are needed";
        bool has_zero = false;
        for (int i = 0; i < n; i++) {
            const cJSON *p = cJSON_GetArrayItem(pts, i), *a = cJSON_GetArrayItem(p, 0), *b = cJSON_GetArrayItem(p, 1);
            if (!cJSON_IsNumber(a) || !cJSON_IsNumber(b)) return "wrong points";
            raw[i] = a->valuedouble;
            val[i] = b->valuedouble;
            has_zero |= val[i] == 0;
        }
        if (!has_zero) return "the zero point is missing";
        if (!calib_fit(raw, val, n, &zero, &scale, &err)) return "these points give no line";
    }
    char now[32] = "";
    if (clock_valid()) clock_iso(clock_now_ms(), now, sizeof(now));
    if (thrust) {
        s.cal.thrust_zero = s.thrust_cal_zero = zero;
        s.cal.thrust_scale = scale;
        s.thrust_state = CAL_DONE;
        s.cell_check = false;
        strlcpy(s.thrust_date, now, sizeof(s.thrust_date));
    } else {
        s.cal.pressure_zero = zero;
        s.cal.pressure_scale = scale;
        s.pressure_state = nominal ? CAL_NOMINAL : CAL_DONE;
        strlcpy(s.pressure_date, now, sizeof(s.pressure_date));
    }
    if (!settings_set(&s)) return "could not save";
    logic_settings_changed();
    cJSON *h = cJSON_CreateObject();
    cJSON_AddStringToObject(h, "date", now);
    cJSON_AddStringToObject(h, "kind", kind);
    cJSON_AddBoolToObject(h, "nominal", nominal);
    cJSON_AddNumberToObject(h, "zero", zero);
    cJSON_AddNumberToObject(h, "scale", scale);
    cJSON_AddNumberToObject(h, "max_error", err);
    if (pts) cJSON_AddItemToObject(h, "points", cJSON_Duplicate(pts, true));
    cal_history_add(h);
    cJSON_Delete(h);
    return NULL;
}
static void restart(void *a) { esp_restart(); }
static const char *cmd_reboot(const cJSON *j)
{
    esp_timer_handle_t t;
    esp_timer_create_args_t a = {.callback = restart, .name = "restart"};
    if (esp_timer_create(&a, &t) == ESP_OK) esp_timer_start_once(t, 700000);
    return NULL;
}

typedef const char *(*cmd_t)(const cJSON *j);
static esp_err_t h_cmd(httpd_req_t *r)
{
    if (!logged_in(r)) return answer(r, "401 Unauthorized", "log in first");
    if (logic_busy()) return result(r, "not while armed, recording or saving");
    cJSON *j = body(r);
    if (r->content_len && !j) return answer(r, "400 Bad Request", "no valid JSON");
    const char *e = ((cmd_t)r->user_ctx)(j);
    cJSON_Delete(j);
    return result(r, e);
}
static esp_err_t h_stop(httpd_req_t *r) /* the only command during a recording */
{
    if (!logged_in(r)) return answer(r, "401 Unauthorized", "log in first");
    return result(r, logic_stop());
}

/* ---- slow work: in its own task, so that live data goes on ---- */
static bool query(httpd_req_t *r, const char *key, char *out, size_t size)
{
    char q[160];
    return httpd_req_get_url_query_str(r, q, sizeof(q)) == ESP_OK && httpd_query_key_value(q, key, out, size) == ESP_OK;
}
static uint32_t query_u32(httpd_req_t *r, const char *key)
{
    char v[16];
    return query(r, key, v, sizeof(v)) ? strtoul(v, NULL, 10) : 0;
}

static esp_err_t w_list(httpd_req_t *r) { return send_json(r, store_list()); }
static esp_err_t w_history(httpd_req_t *r)
{
    char *t = read_file("/int/calibration.jsonl", 256 * 1024);
    cors(r);
    httpd_resp_set_type(r, "text/plain");
    esp_err_t e = httpd_resp_sendstr(r, t ? t : "");
    free(t);
    return e;
}

/* /api/file?store=sd&name=..&file=data.bin[&from=byte&size=bytes] */
static esp_err_t w_file(httpd_req_t *r)
{
    char store[8] = "", name[32] = "", file[16] = "", p[96];
    query(r, "store", store, sizeof(store));
    query(r, "name", name, sizeof(name));
    query(r, "file", file, sizeof(file));
    bool sd = !strcmp(store, "sd");
    if ((!sd && strcmp(store, "int")) || !store_name_ok(name) || (strcmp(file, "data.bin") && strcmp(file, "test.json") && strcmp(file, "data.csv")))
        return answer(r, "400 Bad Request", "wrong store, name or file");
    if (!store_lock(3000)) return answer(r, "503 Service Unavailable", "busy");
    snprintf(p, sizeof(p), "/%s/%s/%s", store, name, file);
    int fd = open(p, O_RDONLY);
    struct stat st;
    char *buf = heap_caps_malloc(16384, MALLOC_CAP_DMA);
    esp_err_t e = ESP_OK;
    if (fd < 0 || fstat(fd, &st) || !buf) {
        e = answer(r, "404 Not Found", "no such file");
    } else {
        uint32_t from = query_u32(r, "from"), left = query_u32(r, "size");
        if (from > st.st_size) from = st.st_size;
        if (!left || left > st.st_size - from) left = st.st_size - from;
        lseek(fd, from, SEEK_SET);
        cors(r);
        httpd_resp_set_type(r, !strcmp(file, "test.json") ? "application/json" : !strcmp(file, "data.csv") ? "text/csv" : "application/octet-stream");
        char cd[80], len[12];
        snprintf(cd, sizeof(cd), "attachment; filename=\"%s_%s\"", name, file);
        snprintf(len, sizeof(len), "%lu", (unsigned long)left);
        httpd_resp_set_hdr(r, "Content-Disposition", cd);
        httpd_resp_set_hdr(r, "X-Size", len);
        httpd_resp_set_hdr(r, "Access-Control-Expose-Headers", "X-Size");
        while (left && e == ESP_OK) {
            int n = logic_busy() ? -1 : read(fd, buf, left < 16384 ? left : 16384);
            if (n <= 0) { e = ESP_FAIL; break; } /* closes the connection: the browser sees that the file is not complete */
            e = httpd_resp_send_chunk(r, buf, n);
            left -= n;
        }
        if (e == ESP_OK) e = httpd_resp_send_chunk(r, NULL, 0);
    }
    if (fd >= 0) close(fd);
    free(buf);
    store_unlock();
    return e;
}

static esp_err_t w_tests(httpd_req_t *r) /* {action, name, ...} */
{
    cJSON *j = body(r);
    const char *a = str(j, "action"), *name = str(j, "name"), *e = "unknown action";
    if (!strcmp(a, "delete")) e = store_delete(name, str(j, "store"));
    else if (!strcmp(a, "restore")) e = store_restore(name);
    else if (!strcmp(a, "details")) e = store_details(name, cJSON_GetObjectItemCaseSensitive(j, "details"));
    else if (!strcmp(a, "date")) {
        const cJSON *m = cJSON_GetObjectItemCaseSensitive(j, "ms");
        e = cJSON_IsNumber(m) && m->valuedouble > 1.5e12 && m->valuedouble < 4e12 ? store_set_date(name, m->valuedouble) : "wrong date";
    }
    cJSON_Delete(j);
    return result(r, e);
}

typedef struct { httpd_req_t *req; esp_err_t (*fn)(httpd_req_t *); } job_t;
static void worker(void *arg)
{
    job_t j;
    for (;;) {
        xQueueReceive(s_jobs, &j, portMAX_DELAY);
        if (j.fn(j.req) != ESP_OK) httpd_sess_trigger_close(s_srv, httpd_req_to_sockfd(j.req));
        httpd_req_async_handler_complete(j.req);
    }
}
static esp_err_t queue_job(httpd_req_t *r)
{
    job_t j = {.fn = r->user_ctx};
    if (logic_busy()) return result(r, "not while armed, recording or saving");
    if (httpd_req_async_handler_begin(r, &j.req) != ESP_OK) return ESP_FAIL;
    if (xQueueSend(s_jobs, &j, 0) != pdTRUE) {
        answer(j.req, "503 Service Unavailable", "busy");
        httpd_req_async_handler_complete(j.req);
    }
    return ESP_OK;
}
static esp_err_t h_job(httpd_req_t *r) { return queue_job(r); }
static esp_err_t h_job_login(httpd_req_t *r) { return logged_in(r) ? queue_job(r) : answer(r, "401 Unauthorized", "log in first"); }

/* ---- WebSocket ---- */
#define CLIENTS 5
#define RAW_MAX 400
typedef struct { int fd; bool raw; uint32_t id, next; } client_t; /* only used in the server task */
static client_t s_cl[CLIENTS];
static int s_ncl;
static volatile bool s_sending;
static char s_text[512];
static struct __attribute__((packed)) { char magic[4]; uint32_t id, from, count; frame_t f[RAW_MAX]; } *s_raw;

static bool ws_send(int i, httpd_ws_type_t type, void *data, size_t len)
{
    httpd_ws_frame_t f = {.type = type, .payload = data, .len = len, .final = true};
    if (httpd_ws_get_fd_info(s_srv, s_cl[i].fd) == HTTPD_WS_CLIENT_WEBSOCKET && httpd_ws_send_frame_async(s_srv, s_cl[i].fd, &f) == ESP_OK) return true;
    httpd_sess_trigger_close(s_srv, s_cl[i].fd);
    s_cl[i] = s_cl[--s_ncl];
    return false;
}

static void push(void *arg) /* in the server task, 10 times per second */
{
    static uint32_t n;
    char *st = s_ncl && n++ % 10 == 0 ? web_status_text() : NULL;
    size_t tl = strlen(s_text), sl = st ? strlen(st) : 0;
    for (int i = s_ncl - 1; i >= 0; i--) {
        if (!ws_send(i, HTTPD_WS_TYPE_TEXT, s_text, tl)) continue;
        if (st && !ws_send(i, HTTPD_WS_TYPE_TEXT, st, sl)) continue;
        client_t *c = &s_cl[i];
        if (!c->raw || !g_rec.id || !(atomic_load(&g_rec.active) || c->id == g_rec.id)) continue;
        if (c->id != g_rec.id) { c->id = g_rec.id; c->next = 0; }
        /* At most three messages per turn: a page that comes back catches up at 12 times the normal speed */
        for (int k = 0; k < 3 && c->next < atomic_load(&g_rec.total); k++) {
            uint32_t m = 0;
            while (m < RAW_MAX && rec_read(c->next + m, &s_raw->f[m])) m++;
            if (!m) { c->next += 1000; break; } /* gone from memory; the page asks for it afterwards */
            memcpy(s_raw->magic, "RAW1", 4);
            s_raw->id = c->id; s_raw->from = c->next; s_raw->count = m;
            if (!ws_send(i, HTTPD_WS_TYPE_BINARY, s_raw, 16 + m * sizeof(frame_t))) break;
            c->next += m;
        }
    }
    free(st);
    s_sending = false;
}

static void num(char *out, float v) { if (isfinite(v)) snprintf(out, 16, "%.2f", v); else strcpy(out, "null"); }
static void live_task(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(100));
        if (s_sending) continue; /* a slow connection: the next message covers this time too */
        live_t l;
        logic_live(&l);
        char temp[16], rel[16];
        num(temp, l.temp);
        if (isnan(l.rel_s)) strcpy(rel, "null"); else snprintf(rel, sizeof(rel), "%.2f", l.rel_s);
        snprintf(s_text, sizeof(s_text),
                 "{\"type\":\"live\",\"state\":\"%s\",\"t\":[%.2f,%.2f,%.2f],\"p\":[%.2f,%.2f,%.2f],\"temp\":%s,\"dig\":%u,\"flags\":%u,"
                 "\"rel\":%s,\"t0\":%s,\"peak\":[%.1f,%.1f],\"rec\":[%lu,%lu]}",
                 logic_state_text(), l.t, l.tmin, l.tmax, l.p, l.pmin, l.pmax, temp, l.digital, l.flags, rel, l.have_t0 ? "true" : "false",
                 l.peak_t, l.peak_p, (unsigned long)l.rec_id, (unsigned long)l.rec_total);
        s_sending = true;
        if (httpd_queue_work(s_srv, push, NULL) != ESP_OK) s_sending = false;
    }
}

static esp_err_t h_ws(httpd_req_t *r)
{
    int fd = httpd_req_to_sockfd(r);
    int i = 0;
    while (i < s_ncl && s_cl[i].fd != fd) i++;
    if (r->method == HTTP_GET) {
        if (i < CLIENTS) { s_cl[i] = (client_t){.fd = fd}; if (i == s_ncl) s_ncl++; return ESP_OK; }
        return ESP_FAIL;
    }
    uint8_t b[32] = {0};
    httpd_ws_frame_t f = {.payload = b};
    esp_err_t e = httpd_ws_recv_frame(r, &f, 0);
    if (e != ESP_OK || f.len >= sizeof(b)) return ESP_FAIL;
    if (f.len && (e = httpd_ws_recv_frame(r, &f, f.len)) != ESP_OK) return e;
    if (f.type != HTTPD_WS_TYPE_TEXT || i == s_ncl) return ESP_OK;
    /* "raw 1 <rec id> <first frame>": every sample; one device at a time, the last one that asks */
    unsigned on = 0; unsigned long id = 0, next = 0;
    if (sscanf((char *)b, "raw %u %lu %lu", &on, &id, &next) >= 1) {
        if (on) for (int k = 0; k < s_ncl; k++) s_cl[k].raw = false;
        s_cl[i].raw = on;
        s_cl[i].id = id;
        s_cl[i].next = next;
    }
    return ESP_OK;
}

void web_start(void)
{
    s_jobs = xQueueCreate(4, sizeof(job_t));
    s_raw = heap_caps_malloc(sizeof(*s_raw), MALLOC_CAP_SPIRAM);
    ESP_ERROR_CHECK(s_jobs && s_raw ? ESP_OK : ESP_ERR_NO_MEM);
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.max_uri_handlers = 28;
    c.max_open_sockets = 10;
    c.lru_purge_enable = true;
    c.uri_match_fn = httpd_uri_match_wildcard;
    c.stack_size = 10240;
    c.task_priority = PRIO_HTTP;
    c.core_id = 0;
    c.send_wait_timeout = 2;
    c.recv_wait_timeout = 3;
    ESP_ERROR_CHECK(httpd_start(&s_srv, &c));
    const httpd_uri_t U[] = {
        {.uri = "/", .method = HTTP_GET, .handler = h_index},
        {.uri = "/ws", .method = HTTP_GET, .handler = h_ws, .is_websocket = true},
        {.uri = "/api/status", .method = HTTP_GET, .handler = h_status},
        {.uri = "/api/settings", .method = HTTP_GET, .handler = h_settings_get},
        {.uri = "/api/tests", .method = HTTP_GET, .handler = h_job, .user_ctx = w_list},
        {.uri = "/api/file", .method = HTTP_GET, .handler = h_job, .user_ctx = w_file},
        {.uri = "/api/cal/history", .method = HTTP_GET, .handler = h_job, .user_ctx = w_history},
        {.uri = "/api/login", .method = HTTP_POST, .handler = h_login},
        {.uri = "/api/stop", .method = HTTP_POST, .handler = h_stop},
        {.uri = "/api/tests", .method = HTTP_POST, .handler = h_job_login, .user_ctx = w_tests},
        {.uri = "/api/details", .method = HTTP_POST, .handler = h_cmd, .user_ctx = cmd_details},
        {.uri = "/api/tare", .method = HTTP_POST, .handler = h_cmd, .user_ctx = cmd_tare},
        {.uri = "/api/time", .method = HTTP_POST, .handler = h_cmd, .user_ctx = cmd_time},
        {.uri = "/api/settings", .method = HTTP_POST, .handler = h_cmd, .user_ctx = cmd_settings},
        {.uri = "/api/wifi", .method = HTTP_POST, .handler = h_cmd, .user_ctx = cmd_wifi},
        {.uri = "/api/wifi/search", .method = HTTP_POST, .handler = h_cmd, .user_ctx = cmd_search},
        {.uri = "/api/cal/mode", .method = HTTP_POST, .handler = h_cmd, .user_ctx = cmd_calmode},
        {.uri = "/api/cal", .method = HTTP_POST, .handler = h_cmd, .user_ctx = cmd_cal},
        {.uri = "/api/reboot", .method = HTTP_POST, .handler = h_cmd, .user_ctx = cmd_reboot},
        {.uri = "/api/*", .method = HTTP_OPTIONS, .handler = h_options},
    };
    for (int i = 0; i < sizeof(U) / sizeof(U[0]); i++) ESP_ERROR_CHECK(httpd_register_uri_handler(s_srv, &U[i]));
    xTaskCreatePinnedToCore(worker, "files", 8192, NULL, PRIO_LOW, NULL, 0);
    xTaskCreatePinnedToCore(live_task, "live", 4096, NULL, PRIO_LOW, NULL, 0);
    ESP_LOGI(TAG, "web server started");
}
