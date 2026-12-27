// SPDX-License-Identifier: GPL-3.0-only
#include "platform.h"
#include <stdatomic.h>
#include <string.h>
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "sys/j2me_vm.h"
#include "sys/j2me_keys.h"
#include "sys/wifi_mgr.h"

nvs_handle_t prefs;
static httpd_handle_t server;
static atomic_bool pending;
// Only the HTTP task touches control state and borrows the VM's front buffer.
static bool storage_ok, attached, waiting, restarting, stopping;
static uint8_t auto_boot = 1;
static const uint16_t *frame;
static int width, height;
static uint32_t generation;
static int64_t release_at;
static char message[192];

static bool start_game(void)
{
    waiting = restarting = false;
    if (!game_path() || j2me_vm_busy()) return false;
    frame = NULL;
    message[0] = 0;
    esp_err_t err = j2me_vm_start(game_path(), game_id(), 240, 320);
    attached = err == ESP_OK;
    if (!attached) snprintf(message, sizeof(message), "VM: %s", esp_err_to_name(err));
    return attached;
}

static void tick(void *unused)
{
    if (release_at && esp_timer_get_time() >= release_at) {
        j2me_keys_release_all();
        release_at = 0;
    }
    if (!j2me_vm_busy()) {
        if (attached) {
            j2me_vm_end_info(message, sizeof(message));
            frame = NULL;
            j2me_vm_detach();
            attached = false;
            stopping = false;
        } else if (restarting || (waiting && wifi_mgr_get_state() == WIFI_MGR_CONNECTED)) {
            start_game();
        }
    }
    pending = false;
}

static esp_err_t reply(httpd_req_t *r, const char *status, const char *msg)
{
    httpd_resp_set_status(r, status);
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(r, msg);
}

static esp_err_t page(httpd_req_t *r)
{
    extern const char html[] asm("_binary_index_html_start");
    httpd_resp_set_hdr(r, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_sendstr(r, html);
}

static esp_err_t status(httpd_req_t *r)
{
    j2me_ime_t ime;
    j2me_vm_ime_get(&ime);
    char ip[16];
    int rssi;
    station_info(ip, &rssi);
    cJSON *o = cJSON_CreateObject();
    if (!o) return ESP_ERR_NO_MEM;
    cJSON_AddBoolToObject(o, "storage", storage_ok);
    cJSON_AddBoolToObject(o, "jar", game_path() != NULL);
    cJSON_AddBoolToObject(o, "auto", auto_boot);
    cJSON_AddBoolToObject(o, "busy", j2me_vm_busy());
    cJSON_AddBoolToObject(o, "stopping", stopping || restarting);
    cJSON_AddBoolToObject(o, "waiting", waiting);
    cJSON_AddStringToObject(o, "message", message);
    cJSON_AddStringToObject(o, "ip", ip);
    cJSON_AddNumberToObject(o, "rssi", rssi);
    cJSON_AddNumberToObject(o, "uptime", esp_timer_get_time()/1000000);
    cJSON_AddNumberToObject(o, "ram", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    cJSON_AddNumberToObject(o, "internal", heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    cJSON_AddBoolToObject(o, "ime", ime.active && j2me_vm_busy());
    cJSON_AddNumberToObject(o, "session", ime.session);
    cJSON_AddBoolToObject(o, "secret", (ime.constraints & 0x10000) != 0);
    char *body = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (!body) return ESP_ERR_NO_MEM;
    httpd_resp_set_type(r, "application/json");
    esp_err_t rc = httpd_resp_sendstr(r, body);
    free(body);
    return rc;
}

static esp_err_t picture(httpd_req_t *r)
{
    if (attached && j2me_vm_frame(&frame, &width, &height)) ++generation;
    char tag[36], previous[36] = "";
    snprintf(tag, sizeof(tag), "%lu", (unsigned long)generation);
    httpd_req_get_hdr_value_str(r, "X-Frame", previous, sizeof(previous));
    if (!frame || !strcmp(previous, tag)) return reply(r, "204 No Content", "");
    char size[32];
    snprintf(size, sizeof(size), "%dx%d", width, height);
    httpd_resp_set_hdr(r, "X-Size", size);
    httpd_resp_set_hdr(r, "X-Frame", tag);
    httpd_resp_set_type(r, "application/octet-stream");
    return httpd_resp_send(r, (const char *)frame, width * height * 2);
}

static bool receive(httpd_req_t *r, void *dest)
{
    size_t pos = 0;
    int64_t until = esp_timer_get_time() + 90000000;
    while (pos < r->content_len) {
        int n = httpd_req_recv(r, (char *)dest + pos, r->content_len - pos);
        if (n <= 0 || esp_timer_get_time() > until) return false;
        pos += n;
    }
    return true;
}

static esp_err_t upload(httpd_req_t *r)
{
    if (!storage_ok || attached || restarting || j2me_vm_busy())
        return reply(r, "409 Conflict", "Hãy dừng game và kiểm tra flash.");
    if (!r->content_len || r->content_len > MAX_JAR)
        return reply(r, "413 Content Too Large", "Tệp JAR tối đa 4 MiB.");
    uint8_t *data = heap_caps_malloc(r->content_len, MALLOC_CAP_SPIRAM);
    if (!data) return reply(r, "503 Unavailable", "Thiếu PSRAM.");
    bool received = receive(r, data);
    esp_err_t rc = received ? install_jar(data, r->content_len) : ESP_FAIL;
    free(data);
    if (!received) return ESP_FAIL;
    if (rc != ESP_OK) return reply(r, "400 Bad Request", "JAR không hợp lệ hoặc lỗi ghi flash.");
    waiting = false;
    message[0] = 0;
    return reply(r, "200 OK", "Đã lưu JAR.");
}

static const char *str_field(cJSON *o, const char *key)
{
    return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, key));
}

static bool number(cJSON *o, const char *name, int min, int max, int *out)
{
    cJSON *v = cJSON_GetObjectItemCaseSensitive(o, name);
    if (!cJSON_IsNumber(v) || v->valuedouble != v->valueint ||
        v->valueint < min || v->valueint > max) return false;
    *out = v->valueint;
    return true;
}

static bool command(cJSON *o)
{
    const char *op = str_field(o, "op");
    if (!op) return false;
    if (!strcmp(op, "wifi")) {
        const char *ssid = str_field(o, "ssid"), *pass = str_field(o, "pass");
        return ssid && pass && set_station(ssid, pass) == ESP_OK;
    }
    if (!strcmp(op, "auto")) {
        cJSON *v = cJSON_GetObjectItem(o, "enabled");
        if (!cJSON_IsBool(v)) return false;
        uint8_t on = cJSON_IsTrue(v);
        if (nvs_set_u8(prefs, "auto", on) != ESP_OK || nvs_commit(prefs) != ESP_OK) return false;
        auto_boot = on;
        if (!on) waiting = false;
        return true;
    }
    if (!strcmp(op, "start")) return !attached && start_game();
    if (!strcmp(op, "stop") || !strcmp(op, "restart")) {
        waiting = false;
        restarting = !strcmp(op, "restart") && game_path();
        stopping = attached;
        j2me_keys_release_all();
        j2me_vm_stop();
        return true;
    }
    if (!j2me_vm_busy() || stopping) return false;
    if (!strcmp(op, "text")) {
        j2me_ime_t ime;
        j2me_vm_ime_get(&ime);
        const char *text = str_field(o, "text");
        cJSON *session = cJSON_GetObjectItem(o, "session");
        if (!text || strlen(text) >= sizeof(ime.text) || !ime.active ||
            !cJSON_IsNumber(session) || session->valuedouble != ime.session) return false;
        j2me_vm_ime_submit(ime.session, text);
        return true;
    }
    int key, x, y, gx, gy;
    release_at = esp_timer_get_time() + 2000000;
    if (!strcmp(op, "hold")) return true;
    if (!strcmp(op, "release")) { j2me_keys_release_all(); return true; }
    if (!strcmp(op, "key")) {
        cJSON *down = cJSON_GetObjectItem(o, "down");
        if (!number(o, "code", -7, '9', &key) || !j2me_key_valid(key) || !cJSON_IsBool(down))
            return false;
        return cJSON_IsTrue(down) ? j2me_key_press(key) : j2me_key_release(key);
    }
    if (!strcmp(op, "touch") && number(o, "x", 0, 319, &x) && number(o, "y", 0, 319, &y) &&
        j2me_vm_map_point(x, y, &gx, &gy)) {
        const char *kind = str_field(o, "kind");
        if (!kind) return false;
        if (!strcmp(kind, "down")) return j2me_ptr_down(gx, gy);
        if (!strcmp(kind, "move")) j2me_ptr_move(gx, gy);
        else if (!strcmp(kind, "up")) j2me_ptr_up(gx, gy);
        else return false;
        return true;
    }
    return false;
}

static esp_err_t api(httpd_req_t *r)
{
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    char key[24];
    if (httpd_req_get_hdr_value_str(r, "X-Admin", key, sizeof(key)) != ESP_OK || !admin_matches(key))
        return reply(r, "401 Unauthorized", "Sai mã quản lý.");
    if (!strcmp(r->uri, "/status")) return status(r);
    if (!strcmp(r->uri, "/frame")) return picture(r);
    if (!strcmp(r->uri, "/jar")) return upload(r);
    char buf[1200];
    if (!r->content_len || r->content_len >= sizeof(buf))
        return reply(r, "400 Bad Request", "Dữ liệu không hợp lệ.");
    if (!receive(r, buf)) return ESP_FAIL;
    buf[r->content_len] = 0;
    cJSON *o = cJSON_ParseWithOpts(buf, NULL, 1);
    bool ok = cJSON_IsObject(o) && command(o);
    cJSON_Delete(o);
    if (!ok) return reply(r, "409 Conflict", "Kiểm tra lệnh hoặc trạng thái game.");
    return reply(r, "200 OK", "OK");
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(nvs_open("avatars3", NVS_READWRITE, &prefs));
    nvs_get_u8(prefs, "auto", &auto_boot);
    storage_ok = storage_init();
    waiting = storage_ok && game_path() && auto_boot;
    network_init();
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 12288;
    cfg.core_id = 1;
    cfg.max_open_sockets = 4;
    cfg.lru_purge_enable = true;
    cfg.send_wait_timeout = 2;
    cfg.recv_wait_timeout = 5;
    ESP_ERROR_CHECK(httpd_start(&server, &cfg));
    const httpd_uri_t routes[] = {
        {.uri="/", .method=HTTP_GET, .handler=page},
        {.uri="/status", .method=HTTP_GET, .handler=api},
        {.uri="/frame", .method=HTTP_GET, .handler=api},
        {.uri="/cmd", .method=HTTP_POST, .handler=api},
        {.uri="/jar", .method=HTTP_POST, .handler=api},
    };
    for (size_t i = 0; i < sizeof(routes)/sizeof(routes[0]); i++)
        ESP_ERROR_CHECK(httpd_register_uri_handler(server, &routes[i]));
    while (true) {
        network_tick();
        if (!atomic_exchange(&pending, true) && httpd_queue_work(server, tick, NULL) != ESP_OK)
            pending = false;
        vTaskDelay(pdMS_TO_TICKS(120));
    }
}
