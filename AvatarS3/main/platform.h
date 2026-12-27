// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "nvs.h"

#define MAX_JAR (4u * 1024 * 1024)
extern nvs_handle_t prefs;
bool storage_init(void);
const char *game_path(void);
uint32_t game_id(void);
esp_err_t install_jar(const uint8_t *data, size_t len);

void network_init(void);
void network_tick(void);
bool admin_matches(const char *key);
esp_err_t set_station(const char *ssid, const char *pass);
void station_info(char ip[16], int *rssi);
