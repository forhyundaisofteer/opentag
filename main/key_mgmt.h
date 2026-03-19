#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#define KEY_SIZE_BYTES  56
#define KEY_X_SIZE      28

esp_err_t key_mgmt_init(void);
const uint8_t *key_mgmt_get_pubkey(void);
uint32_t key_mgmt_get_epoch(void);
uint32_t key_mgmt_get_wake_count(void);
