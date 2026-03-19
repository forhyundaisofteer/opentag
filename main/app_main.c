#include <stdio.h>
#include <inttypes.h>
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

#include "key_mgmt.h"
#include "ble_adv.h"
#include "power_mgmt.h"
#include "sdkconfig.h"

static const char *TAG = "app_main";

void app_main(void)
{
    ESP_LOGI(TAG, "OpenTag boot");
    ESP_LOGI(TAG, "Cycle config: adv=%d ms, sleep=%d s, key_rot=%d min",
             CONFIG_OPENTAG_ADV_DURATION_MS,
             CONFIG_OPENTAG_SLEEP_DURATION_S,
             CONFIG_OPENTAG_KEY_ROTATION_INTERVAL_MIN);

    esp_err_t err = key_mgmt_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "key_mgmt_init failed: %s", esp_err_to_name(err));
        power_mgmt_sleep(CONFIG_OPENTAG_SLEEP_DURATION_S);
    }

    ESP_LOGI(TAG, "Wake #%" PRIu32 ", key epoch %" PRIu32,
             key_mgmt_get_wake_count(), key_mgmt_get_epoch());

    EventGroupHandle_t ble_done = xEventGroupCreate();
    configASSERT(ble_done);

    BaseType_t ret = xTaskCreate(
        ble_adv_task, "ble_adv", 8192,
        (void *)ble_done, 5, NULL
    );

    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create ble_adv_task");
        vEventGroupDelete(ble_done);
        power_mgmt_sleep(CONFIG_OPENTAG_SLEEP_DURATION_S);
    }

    xEventGroupWaitBits(ble_done, BLE_ADV_DONE_BIT,
                        pdFALSE, pdTRUE, portMAX_DELAY);
    vEventGroupDelete(ble_done);

    power_mgmt_sleep(CONFIG_OPENTAG_SLEEP_DURATION_S);
}
