#include "save.h"

#include <stdlib.h>
#include <string.h>
#include "esp_crc.h"
#include "nvs.h"
#include "nvs_flash.h"

#define SAVE_NAMESPACE "mochi"
#define SAVE_MAGIC     0x4D4F4348u

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t length;
    uint32_t crc;
} save_header_t;

static uint32_t s_writes;

esp_err_t save_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        err = nvs_flash_erase();
        if (err != ESP_OK) {
            return err;
        }
        err = nvs_flash_init();
    }
    return err;
}

esp_err_t save_write_blob(const char *key, uint16_t version, const void *data, size_t len)
{
    if (len > 0xFFFF) {
        return ESP_ERR_INVALID_SIZE;
    }
    size_t total = sizeof(save_header_t) + len;
    uint8_t *buf = malloc(total);
    if (buf == NULL) {
        return ESP_ERR_NO_MEM;
    }
    save_header_t hdr = {
        .magic = SAVE_MAGIC,
        .version = version,
        .length = (uint16_t)len,
        .crc = esp_crc32_le(0, data, len),
    };
    memcpy(buf, &hdr, sizeof(hdr));
    memcpy(buf + sizeof(hdr), data, len);
    nvs_handle_t h;
    esp_err_t err = nvs_open(SAVE_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, key, buf, total);
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    free(buf);
    if (err == ESP_OK) {
        s_writes++;
    }
    return err;
}

esp_err_t save_read_blob(const char *key, uint16_t version, void *data, size_t len)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(SAVE_NAMESPACE, NVS_READONLY, &h);
    if (err != ESP_OK) {
        return err;
    }
    size_t total = 0;
    err = nvs_get_blob(h, key, NULL, &total);
    if (err != ESP_OK) {
        nvs_close(h);
        return err;
    }
    if (total != sizeof(save_header_t) + len) {
        nvs_close(h);
        return ESP_ERR_INVALID_SIZE;
    }
    uint8_t *buf = malloc(total);
    if (buf == NULL) {
        nvs_close(h);
        return ESP_ERR_NO_MEM;
    }
    err = nvs_get_blob(h, key, buf, &total);
    nvs_close(h);
    if (err == ESP_OK) {
        save_header_t hdr;
        memcpy(&hdr, buf, sizeof(hdr));
        const uint8_t *payload = buf + sizeof(hdr);
        if (hdr.magic != SAVE_MAGIC || hdr.version != version || hdr.length != len) {
            err = ESP_ERR_INVALID_VERSION;
        } else if (hdr.crc != esp_crc32_le(0, payload, len)) {
            err = ESP_ERR_INVALID_CRC;
        } else {
            memcpy(data, payload, len);
        }
    }
    free(buf);
    return err;
}

esp_err_t save_erase_key(const char *key)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(SAVE_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_erase_key(h, key);
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

uint32_t save_write_count(void)
{
    return s_writes;
}
