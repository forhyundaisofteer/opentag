#include "power_mgmt.h"

#include <inttypes.h>
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_bt.h"
#include "driver/gpio.h"
#include "sdkconfig.h"

static const char *TAG = "power_mgmt";

void power_mgmt_sleep(uint32_t sleep_duration_s)
{
    ESP_LOGI(TAG, "Entering deep sleep for %" PRIu32 " s", sleep_duration_s);

    gpio_deep_sleep_hold_en();
    esp_sleep_enable_timer_wakeup((uint64_t)sleep_duration_s * 1000000ULL);

    esp_bt_controller_disable();
    esp_bt_controller_deinit();

    ESP_LOGI(TAG, "Sleeping now");
    esp_deep_sleep_start();
}
