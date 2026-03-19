#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#define BLE_ADV_DONE_BIT  BIT0

void ble_adv_task(void *pvParameters);
