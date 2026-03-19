#include "key_mgmt.h"

#include <string.h>
#include <inttypes.h>
#include "esp_log.h"
#include "esp_random.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_attr.h"
#include "sdkconfig.h"

static const char *TAG = "key_mgmt";

#define RTC_MAGIC  0xDEADBEEF

RTC_NOINIT_ATTR static uint32_t rtc_magic;
RTC_NOINIT_ATTR static uint32_t rtc_wake_count;
RTC_NOINIT_ATTR static uint32_t rtc_key_epoch;
RTC_NOINIT_ATTR static uint8_t  rtc_pubkey[KEY_SIZE_BYTES];

static bool     s_initialised = false;
static uint8_t  s_pubkey[KEY_SIZE_BYTES];
static uint32_t s_epoch      = 0;
static uint32_t s_wake_count = 0;

static void epoch_to_nvs_key(uint32_t epoch, char out[8])
{
    uint32_t idx = epoch % CONFIG_OPENTAG_MAX_KEYS;
    snprintf(out, 8, "k%03" PRIu32, idx);
}

static esp_err_t load_key_from_nvs(uint32_t epoch, uint8_t pubkey[KEY_SIZE_BYTES])
{
    nvs_handle_t nvs;
    esp_err_t err;

    err = nvs_open(CONFIG_OPENTAG_NVS_NAMESPACE, NVS_READONLY, &nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return err;
    }

    char nvs_key[8];
    epoch_to_nvs_key(epoch, nvs_key);

    size_t len = KEY_SIZE_BYTES;
    err = nvs_get_blob(nvs, nvs_key, pubkey, &len);
    nvs_close(nvs);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_get_blob('%s') failed: %s", nvs_key, esp_err_to_name(err));
        return err;
    }
    if (len != KEY_SIZE_BYTES) {
        ESP_LOGE(TAG, "Key '%s' bad size %u (expected %d)", nvs_key, (unsigned)len, KEY_SIZE_BYTES);
        return ESP_ERR_INVALID_SIZE;
    }

    ESP_LOGI(TAG, "Loaded key epoch %" PRIu32 " (NVS '%s')", epoch, nvs_key);
    return ESP_OK;
}

esp_err_t key_mgmt_init(void)
{
    esp_err_t err;
    bool first_boot = (rtc_magic != RTC_MAGIC);

    if (first_boot) {
        ESP_LOGI(TAG, "First boot detected, initialising RTC state");
        rtc_magic      = RTC_MAGIC;
        rtc_wake_count = 0;
        rtc_key_epoch  = 0;
        memset(rtc_pubkey, 0, KEY_SIZE_BYTES);
    } else {
        rtc_wake_count++;
    }

    uint32_t elapsed_min = (rtc_wake_count * CONFIG_OPENTAG_SLEEP_DURATION_S) / 60;
    uint32_t new_epoch   = elapsed_min / CONFIG_OPENTAG_KEY_ROTATION_INTERVAL_MIN;

    bool epoch_changed = (first_boot || new_epoch != rtc_key_epoch);

    if (epoch_changed) {
        rtc_key_epoch = new_epoch;

        err = nvs_flash_init();
        if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
            ESP_LOGW(TAG, "NVS needs erase, erasing…");
            ESP_ERROR_CHECK(nvs_flash_erase());
            err = nvs_flash_init();
        }
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "nvs_flash_init failed: %s", esp_err_to_name(err));
            return err;
        }

        err = load_key_from_nvs(rtc_key_epoch, rtc_pubkey);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to load key for epoch %" PRIu32, rtc_key_epoch);
            return err;
        }
        nvs_flash_deinit();
    } else {
        ESP_LOGI(TAG, "Using RTC-cached key for epoch %" PRIu32
                 " (wake %" PRIu32 ")", rtc_key_epoch, rtc_wake_count);
    }

    memcpy(s_pubkey, rtc_pubkey, KEY_SIZE_BYTES);
    s_epoch      = rtc_key_epoch;
    s_wake_count = rtc_wake_count;
    s_initialised = true;

    ESP_LOGI(TAG, "key_mgmt ready: wake=%" PRIu32 " epoch=%" PRIu32
             " pubkey[0]=0x%02X", s_wake_count, s_epoch, s_pubkey[0]);
    return ESP_OK;
}

const uint8_t *key_mgmt_get_pubkey(void)
{
    return s_initialised ? s_pubkey : NULL;
}

uint32_t key_mgmt_get_epoch(void)
{
    return s_epoch;
}

uint32_t key_mgmt_get_wake_count(void)
{
    return s_wake_count;
}
