/*
 * Modbus Master Component Header
 */
#pragma once

#include "esp_err.h"
#include "json_utils.h"  // for measurement_t

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize Modbus Master
 * 
 * @return esp_err_t ESP_OK on success
 */
esp_err_t mb_master_init(void);

/**
 * @brief Read measurement data from Modbus slaves (all slaves)
 * 
 * @param out Pointer to measurement_t structure to store the data
 * @return esp_err_t ESP_OK on success
 */
esp_err_t mb_master_read_measurement(measurement_t *out);

/**
 * @brief Read measurement data from Slave 1 (Power Meter) - all parameters
 * 
 * @param out Pointer to measurement_t structure to store the data
 * @return esp_err_t ESP_OK on success
 */
esp_err_t mb_master_read_slave1(measurement_t *out);

/**
 * @brief Read measurement data from Slave 2 (Temperature Controller)
 * 
 * @param out Pointer to measurement_t structure to store the data
 * @return esp_err_t ESP_OK on success
 */
esp_err_t mb_master_read_slave2(measurement_t *out);

#ifdef __cplusplus
}
#endif

