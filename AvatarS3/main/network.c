// SPDX-License-Identifier: GPL-3.0-only
#include "platform.h"
#include <stdio.h>
#include <stdatomic.h>
#include <string.h>
#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "bootloader_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_netif_sntp.h"
#include "sys/wifi_mgr.h"

static char password[21], ap_name[32];
static esp_netif_t *sta;
static atomic_bool connected;
static atomic_bool configured;

wifi_mgr_state_t wifi_mgr_get_state(void)
{
    return connected ? WIFI_MGR_CONNECTED : WIFI_MGR_IDLE;
}

bool admin_matches(const char *key)
{
    if (strlen(key) != sizeof(password) - 1) return false;
    volatile uint8_t diff = 0;
    for (int i = 0; i < sizeof(password) - 1; i++) diff |= key[i] ^ password[i];
    return !diff;
}

static void event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        connected = true;
        ip_event_got_ip_t *ip = data;
        printf("AvatarS3 LAN http://" IPSTR "/\n", IP2STR(&ip->ip_info.ip));
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        connected = false;
    }
}

void station_info(char ip[16], int *rssi)
{
    esp_netif_ip_info_t addr;
    wifi_ap_record_t ap;
    *ip = 0;
    *rssi = 0;
    if (connected && esp_netif_get_ip_info(sta, &addr) == ESP_OK &&
        esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        snprintf(ip, 16, IPSTR, IP2STR(&addr.ip));
        *rssi = ap.rssi;
    }
}

esp_err_t set_station(const char *ssid, const char *pass)
{
    size_t n = strlen(ssid), m = strlen(pass);
    wifi_config_t cfg = {0};
    if (!n || n > sizeof(cfg.sta.ssid) || m > 63 || (m && m < 8))
        return ESP_ERR_INVALID_ARG;
    memcpy(cfg.sta.ssid, ssid, n);
    memcpy(cfg.sta.password, pass, m);
    cfg.sta.threshold.authmode = m ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    cfg.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    configured = false;
    connected = false;
    esp_wifi_disconnect();
    esp_err_t rc = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    configured = true;
    if (rc == ESP_OK) esp_wifi_connect();
    return rc;
}

void network_tick(void)
{
    static int64_t next;
    static bool pressed, time_started;
    bool held = !gpio_get_level(GPIO_NUM_0);
    if (held && !pressed) {
        printf("\n%s  http://192.168.4.1/  Wi-Fi + Web key: %s\n", ap_name, password);
        fflush(stdout);
    }
    pressed = held;
    if (connected && !time_started) {
        esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        time_started = esp_netif_sntp_init(&config) == ESP_OK;
    }
    if (configured && !connected && esp_timer_get_time() >= next) {
        esp_wifi_connect();
        next = esp_timer_get_time() + 10000000;
    }
}

void network_init(void)
{
    // Before radio startup use the hardware entropy source during initial provisioning.
    size_t len = sizeof(password);
    esp_err_t err = nvs_get_str(prefs, "admin", password, &len);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        uint8_t bytes[10];
        bootloader_random_enable();
        esp_fill_random(bytes, sizeof(bytes));
        bootloader_random_disable();
        for (int i = 0; i < sizeof(bytes); i++) snprintf(password + i*2, 3, "%02x", bytes[i]);
        ESP_ERROR_CHECK(nvs_set_str(prefs, "admin", password));
        ESP_ERROR_CHECK(nvs_commit(prefs));
    } else ESP_ERROR_CHECK(err);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    sta = esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, event, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_wifi_get_mac(WIFI_IF_AP, mac));
    snprintf(ap_name, sizeof(ap_name), "AvatarS3-%02X%02X%02X", mac[3], mac[4], mac[5]);
    wifi_config_t ap = {0}, current;
    strcpy((char *)ap.ap.ssid, ap_name);
    strcpy((char *)ap.ap.password, password);
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap.ap.max_connection = 3;
    ap.ap.channel = 1;
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    ESP_ERROR_CHECK(esp_wifi_get_config(WIFI_IF_STA, &current));
    configured = current.sta.ssid[0] != 0;
    ESP_ERROR_CHECK(esp_wifi_start());
    gpio_config_t button = {.pin_bit_mask = 1ULL << GPIO_NUM_0, .mode = GPIO_MODE_INPUT,
                            .pull_up_en = GPIO_PULLUP_ENABLE};
    ESP_ERROR_CHECK(gpio_config(&button));
    printf("AvatarS3 ready. Press BOOT briefly for Wi-Fi and Web key.\n");
}
