#include "ble_adv.h"
#include "key_mgmt.h"

#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"

static const char *TAG = "ble_adv";

#define APPLE_COMPANY_ID_0  0x4C
#define APPLE_COMPANY_ID_1  0x00
#define FINDMY_TYPE         0x12
#define FINDMY_LENGTH       0x19

static esp_timer_handle_t  s_adv_timer   = NULL;
static EventGroupHandle_t  s_done_group  = NULL;
static bool                s_hs_synced   = false;

static void build_manufacturer_data(const uint8_t *pubkey, uint8_t out[28])
{
    out[0] = APPLE_COMPANY_ID_0;
    out[1] = APPLE_COMPANY_ID_1;
    out[2] = FINDMY_TYPE;
    out[3] = FINDMY_LENGTH;
    out[4] = pubkey[0] >> 6;
    memcpy(&out[5], pubkey, 22);
    out[27] = pubkey[0] & 0x3F;
}

static esp_err_t set_random_address(const uint8_t *pubkey)
{
    ble_addr_t addr;
    addr.type = BLE_ADDR_RANDOM;

    addr.val[0] = pubkey[5];
    addr.val[1] = pubkey[4];
    addr.val[2] = pubkey[3];
    addr.val[3] = pubkey[2];
    addr.val[4] = pubkey[1];
    addr.val[5] = 0xC0 | (pubkey[0] & 0x3F);

    int rc = ble_hs_id_set_rnd(addr.val);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_hs_id_set_rnd failed: %d", rc);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "BLE addr: %02X:%02X:%02X:%02X:%02X:%02X",
             addr.val[5], addr.val[4], addr.val[3],
             addr.val[2], addr.val[1], addr.val[0]);
    return ESP_OK;
}

static void stop_advertising_cb(void *arg)
{
    (void)arg;
    ESP_LOGI(TAG, "Advertisement duration elapsed, stopping");
    int rc = ble_gap_adv_stop();
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGW(TAG, "ble_gap_adv_stop rc=%d", rc);
    }
    nimble_port_stop();
}

static void start_advertising(void)
{
    const uint8_t *pubkey = key_mgmt_get_pubkey();
    if (!pubkey) {
        ESP_LOGE(TAG, "No public key available");
        nimble_port_stop();
        return;
    }

    if (set_random_address(pubkey) != ESP_OK) {
        nimble_port_stop();
        return;
    }

    uint8_t mfr_data[28];
    build_manufacturer_data(pubkey, mfr_data);

    uint8_t adv_raw[31];
    adv_raw[0] = 1 + 28;
    adv_raw[1] = 0xFF;
    memcpy(&adv_raw[2], mfr_data, 28);
    adv_raw[30] = 0x00;

    struct ble_gap_adv_params adv_params = {
        .conn_mode     = BLE_GAP_CONN_MODE_NON,
        .disc_mode     = BLE_GAP_DISC_MODE_NON,
        .itvl_min      = BLE_GAP_ADV_FAST_INTERVAL2_MIN,
        .itvl_max      = BLE_GAP_ADV_FAST_INTERVAL2_MAX,
        .channel_map   = 0,
        .filter_policy = BLE_HCI_ADV_FILT_NONE,
        .high_duty_cycle = 0,
    };

    int rc = ble_gap_adv_set_data(adv_raw, 30);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_set_data failed: %d", rc);
        nimble_port_stop();
        return;
    }

    ble_gap_adv_rsp_set_data(NULL, 0);

    rc = ble_gap_adv_start(BLE_OWN_ADDR_RANDOM, NULL, BLE_HS_FOREVER,
                           &adv_params, NULL, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_start failed: %d", rc);
        nimble_port_stop();
        return;
    }

    ESP_LOGI(TAG, "Advertising for %d ms", CONFIG_OPENTAG_ADV_DURATION_MS);

    esp_timer_create_args_t timer_args = {
        .callback        = stop_advertising_cb,
        .arg             = NULL,
        .dispatch_method = ESP_TIMER_TASK,
        .name            = "adv_stop",
    };
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &s_adv_timer));
    ESP_ERROR_CHECK(esp_timer_start_once(s_adv_timer,
                                         (uint64_t)CONFIG_OPENTAG_ADV_DURATION_MS * 1000ULL));
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "NimBLE reset, reason=%d", reason);
}

static void on_sync(void)
{
    ESP_LOGI(TAG, "NimBLE host synced");
    s_hs_synced = true;
    start_advertising();
}

static void nimble_host_task(void *param)
{
    nimble_port_run();

    if (s_adv_timer) {
        esp_timer_stop(s_adv_timer);
        esp_timer_delete(s_adv_timer);
        s_adv_timer = NULL;
    }

    nimble_port_freertos_deinit();
}

void ble_adv_task(void *pvParameters)
{
    s_done_group = (EventGroupHandle_t)pvParameters;
    s_hs_synced  = false;

    ESP_ERROR_CHECK(nimble_port_init());

    ble_hs_cfg.reset_cb  = on_reset;
    ble_hs_cfg.sync_cb   = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    nimble_port_freertos_init(nimble_host_task);

    vTaskDelay(pdMS_TO_TICKS(200));

    nimble_port_deinit();

    ESP_LOGI(TAG, "BLE advertisement cycle complete");
    xEventGroupSetBits(s_done_group, BLE_ADV_DONE_BIT);

    vTaskDelete(NULL);
}
