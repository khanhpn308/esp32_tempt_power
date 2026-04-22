#include "time_utils.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include <string.h>
#include <time.h>
#include <sys/time.h>
#include <stdbool.h>

static const char *TAG = "TIME_UTILS";
static bool s_time_synced = false;
static int64_t s_boot_time_ms = 0;  // Thời gian boot (Unix timestamp ms), 0 nếu chưa sync
static int64_t s_boot_tick_ms = 0;  // Thời gian boot từ esp_timer (ms từ khi boot)

// Callback khi SNTP đồng bộ thời gian thành công
// Callback này được ESP-IDF gọi CHỈ KHI SNTP thực sự nhận được response từ NTP server
// và cập nhật thời gian thành công. KHÔNG phải đoán hay timeout.
static void sntp_sync_time_cb(struct timeval *tv)
{
    // Kiểm tra timestamp hợp lệ (phải > 0 và không quá cũ)
    // Unix timestamp cho năm 2020 trở đi: >= 1577836800 (1/1/2020)
    const time_t MIN_VALID_TIMESTAMP = 1577836800;
    
    if (tv->tv_sec < MIN_VALID_TIMESTAMP) {
        ESP_LOGW(TAG, "SNTP sync callback received but timestamp invalid: %ld", tv->tv_sec);
        return;  // Không cập nhật nếu timestamp không hợp lệ
    }
    
    s_time_synced = true;
    // Lưu thời gian Unix khi sync thành công
    s_boot_time_ms = (int64_t)tv->tv_sec * 1000LL + tv->tv_usec / 1000LL;
    // Lưu thời gian từ boot tại thời điểm sync
    s_boot_tick_ms = esp_timer_get_time() / 1000ULL;
    ESP_LOGI(TAG, "Time synchronized! Unix timestamp: %ld (boot offset: %lld ms)", 
             tv->tv_sec, s_boot_tick_ms);
}

esp_err_t time_utils_init(void)
{
    ESP_LOGI(TAG, "Initializing SNTP...");
    
    // Cấu hình SNTP (ESP-IDF v5.x sử dụng esp_sntp_* functions)
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    
    // Sử dụng NTP server của Google (có thể thay đổi)
    esp_sntp_setservername(0, "pool.ntp.org");
    
    // Có thể thêm server backup
    // esp_sntp_setservername(1, "time.google.com");
    // esp_sntp_setservername(2, "time.cloudflare.com");
    
    // Set timezone (UTC+7 cho Việt Nam)
    // Format POSIX: "<+07>-7" (offset +7 giờ, không có DST)
    // Hoặc có thể dùng "GMT-7" nhưng format POSIX chuẩn hơn
    setenv("TZ", "<+07>-7", 1);
    tzset();
    
    // Đăng ký callback khi đồng bộ thành công
    esp_sntp_set_time_sync_notification_cb(sntp_sync_time_cb);
    
    // Khởi động SNTP
    esp_sntp_init();
    
    ESP_LOGI(TAG, "SNTP initialized, waiting for time sync...");
    
    return ESP_OK;
}

time_t time_utils_get_timestamp(void)
{
    // Nếu đã sync, dùng Unix timestamp chính xác
    if (s_time_synced) {
        struct timeval tv;
        if (gettimeofday(&tv, NULL) == 0) {
            // Kiểm tra timestamp hợp lệ (phải > 0 và không quá cũ)
            const time_t MIN_VALID_TIMESTAMP = 1577836800;  // 1/1/2020
            if (tv.tv_sec >= MIN_VALID_TIMESTAMP) {
                // Timestamp hợp lệ, đang sync thực sự
                return tv.tv_sec;
            }
            // Timestamp không hợp lệ, có thể WiFi mất, dùng fallback
        }
    }
    
    // Fallback: Nếu chưa sync hoặc gettimeofday fail, dùng relative time từ boot
    if (s_boot_time_ms > 0 && s_boot_tick_ms > 0) {
        int64_t current_tick_ms = esp_timer_get_time() / 1000ULL;
        int64_t elapsed_ms = current_tick_ms - s_boot_tick_ms;
        return (time_t)((s_boot_time_ms + elapsed_ms) / 1000LL);
    }
    
    // Nếu chưa từng sync, trả về 0 để báo hiệu timestamp không chính xác
    return 0;
}

int64_t time_utils_get_timestamp_ms(void)
{
    // Nếu đã sync, dùng Unix timestamp chính xác
    if (s_time_synced) {
        struct timeval tv;
        if (gettimeofday(&tv, NULL) == 0) {
            // Kiểm tra timestamp hợp lệ (phải > 0 và không quá cũ)
            const time_t MIN_VALID_TIMESTAMP = 1577836800;  // 1/1/2020
            if (tv.tv_sec >= MIN_VALID_TIMESTAMP) {
                // Timestamp hợp lệ, đang sync thực sự
                return (int64_t)tv.tv_sec * 1000LL + tv.tv_usec / 1000LL;
            }
            // Timestamp không hợp lệ, có thể WiFi mất, dùng fallback
        }
    }
    
    // Fallback: Nếu chưa sync hoặc gettimeofday fail, dùng relative time từ boot
    // Tính toán dựa trên thời gian đã sync trước đó (nếu có)
    if (s_boot_time_ms > 0 && s_boot_tick_ms > 0) {
        int64_t current_tick_ms = esp_timer_get_time() / 1000ULL;
        int64_t elapsed_ms = current_tick_ms - s_boot_tick_ms;
        return s_boot_time_ms + elapsed_ms;
    }
    
    // Nếu chưa từng sync, trả về 0 để báo hiệu timestamp không chính xác
    return 0;
}

bool time_utils_is_synchronized(void)
{
    // Kiểm tra cả flag và xác minh timestamp thực tế
    if (s_time_synced) {
        struct timeval tv;
        if (gettimeofday(&tv, NULL) == 0) {
            // Kiểm tra timestamp hợp lệ (phải > 0 và không quá cũ)
            const time_t MIN_VALID_TIMESTAMP = 1577836800;  // 1/1/2020
            if (tv.tv_sec >= MIN_VALID_TIMESTAMP) {
                return true;  // Đã sync và timestamp hợp lệ
            } else {
                // Timestamp không hợp lệ, có thể WiFi mất sau khi sync
                ESP_LOGW(TAG, "Sync flag set but timestamp invalid: %ld", tv.tv_sec);
                // Không reset flag để vẫn có thể dùng fallback
            }
        }
    }
    return false;
}

esp_err_t time_utils_format_datetime(time_t timestamp, char *buffer, size_t buffer_size)
{
    if (buffer == NULL || buffer_size < 20) {
        return ESP_ERR_INVALID_ARG;
    }
    
    struct tm timeinfo;
    localtime_r(&timestamp, &timeinfo);
    
    // Format: "YYYY-MM-DD HH:MM:SS"
    int ret = strftime(buffer, buffer_size, "%Y-%m-%d %H:%M:%S", &timeinfo);
    if (ret == 0) {
        return ESP_ERR_INVALID_SIZE;
    }
    
    return ESP_OK;
}

esp_err_t time_utils_format_current_datetime(char *buffer, size_t buffer_size)
{
    time_t now = time_utils_get_timestamp();
    if (now == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    return time_utils_format_datetime(now, buffer, buffer_size);
}

