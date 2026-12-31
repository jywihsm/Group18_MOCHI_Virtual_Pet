#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t save_init(void);
esp_err_t save_write_blob(const char *key, uint16_t version, const void *data, size_t len);
esp_err_t save_read_blob(const char *key, uint16_t version, void *data, size_t len);
esp_err_t save_erase_key(const char *key);
uint32_t save_write_count(void);
