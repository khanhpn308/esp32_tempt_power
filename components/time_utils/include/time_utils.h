#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize SNTP time synchronization
 * 
 * @return esp_err_t ESP_OK on success
 */
esp_err_t time_utils_init(void);

/**
 * @brief Get current Unix timestamp (seconds since epoch)
 * 
 * @return time_t Unix timestamp, or 0 if time not synchronized
 */
time_t time_utils_get_timestamp(void);

/**
 * @brief Get current Unix timestamp in milliseconds
 * 
 * @return int64_t Milliseconds since epoch. 
 *         Returns 0 if time never synchronized.
 *         If previously synchronized but WiFi lost, returns estimated time based on boot offset.
 */
int64_t time_utils_get_timestamp_ms(void);

/**
 * @brief Check if time is synchronized
 * 
 * @return true if time is synchronized, false otherwise
 */
bool time_utils_is_synchronized(void);

/**
 * @brief Format timestamp to datetime string (format: "YYYY-MM-DD HH:MM:SS")
 * 
 * @param timestamp Unix timestamp
 * @param buffer Output buffer
 * @param buffer_size Size of output buffer (should be at least 20 bytes)
 * @return esp_err_t ESP_OK on success
 */
esp_err_t time_utils_format_datetime(time_t timestamp, char *buffer, size_t buffer_size);

/**
 * @brief Format current time to datetime string
 * 
 * @param buffer Output buffer
 * @param buffer_size Size of output buffer (should be at least 20 bytes)
 * @return esp_err_t ESP_OK on success
 */
esp_err_t time_utils_format_current_datetime(char *buffer, size_t buffer_size);

#ifdef __cplusplus
}
#endif

