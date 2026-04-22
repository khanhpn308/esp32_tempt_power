#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "sdkconfig.h"

#include "mb_master.h"

#include "json_utils.h"

#include "time_utils.h"

#define LED_WIFI_GPIO CONFIG_LED_WIFI_GPIO
#define LED_ESP32_NODE_GPIO CONFIG_LED_ESP32_NODE_GPIO
#define LED_MODBUS_READING_GPIO CONFIG_LED_MODBUS_READING_GPIO
#define MODBUS_SWITCH_GPIO CONFIG_MODBUS_ENABLE_SWITCH_GPIO
#define MODBUS_SWITCH_ACTIVE_HIGH CONFIG_MODBUS_SWITCH_ACTIVE_HIGH
static const char *TAG = "MAIN";

static bool wifi_ok = false;

static bool wifi_reconnect_pending = false; // Flag để trigger WiFi reconnect
static int wifi_reconnect_delay_ms = 2000;  // Delay ban đầu giữa các lần reconnect (2 giây)
#define MIN_WIFI_RECONNECT_INTERVAL_MS 2000 // Khoảng cách tối thiểu giữa các lần reconnect
#define MAX_WIFI_RECONNECT_DELAY_MS 10000   // Delay tối đa (10 giây)

// FIX: Mutex để bảo vệ các biến global khỏi race condition
static SemaphoreHandle_t state_mutex = NULL;

static measurement_t s_last_modbus_data = {0};

static SemaphoreHandle_t s_data_mutex = NULL; // Mutex để bảo vệ shared data

// Helper functions để truy cập state an toàn
static bool get_wifi_ok(void)
{
    bool val = false;
    if (state_mutex)
    {
        xSemaphoreTake(state_mutex, portMAX_DELAY);
        val = wifi_ok;
        xSemaphoreGive(state_mutex);
    }
    return val;
}

static void set_wifi_ok(bool val)
{
    if (state_mutex)
    {
        xSemaphoreTake(state_mutex, portMAX_DELAY);
        wifi_ok = val;
        xSemaphoreGive(state_mutex);
    }
}

static bool get_wifi_reconnect_pending(void)
{
    bool val = false;
    if (state_mutex)
    {
        xSemaphoreTake(state_mutex, portMAX_DELAY);
        val = wifi_reconnect_pending;
        xSemaphoreGive(state_mutex);
    }
    return val;
}

static void set_wifi_reconnect_pending(bool val)
{
    if (state_mutex)
    {
        xSemaphoreTake(state_mutex, portMAX_DELAY);
        wifi_reconnect_pending = val;
        xSemaphoreGive(state_mutex);
    }
}

// Hàm helper để lưu dữ liệu modbus gần đây nhất
static void save_modbus_data(const measurement_t *m)
{
    if (s_data_mutex && m)
    {
        xSemaphoreTake(s_data_mutex, portMAX_DELAY);
        memcpy(&s_last_modbus_data, m, sizeof(measurement_t));
        xSemaphoreGive(s_data_mutex);
    }
}

// Hàm helper để xử lý và gửi dữ liệu kết hợp (non-blocking)
static void process_and_send_combined_data(measurement_t *modbus_data, const vibration_data_t *vib_data)
{
    // Lưu dữ liệu gần đây nhất
    if (modbus_data)
    {
        save_modbus_data(modbus_data);
    }

    measurement_t latest_modbus = {0};
    if (!modbus_data && s_data_mutex)
    {
        xSemaphoreTake(s_data_mutex, portMAX_DELAY);
        memcpy(&latest_modbus, &s_last_modbus_data, sizeof(measurement_t));
        xSemaphoreGive(s_data_mutex);
    }

    const measurement_t *modbus_to_use = modbus_data ? modbus_data : &latest_modbus;

    // Tạo JSON kết hợp
    char json[1024]; // Buffer size để chứ modbus
    build_combined_json(modbus_to_use, vib_data, json, (int)sizeof(json));

    ESP_LOGI(TAG, "%s", json);
}
// Hàm helper để xử lý và gửi dữ liệu modbus (non-blocking)
static void process_and_send_data(measurement_t *m)
{
    // Cập nhật timestamp (Unix timestamp in milliseconds)
    m->ts_ms = time_utils_get_timestamp_ms();

    // Gửi kết hợp với vibration data gần đây nhất
    process_and_send_combined_data(m, NULL);
}
// Kiểm tra switch có bật Modbus không
static bool is_modbus_switch_enabled(void)
{
    // Nếu không dùng switch (GPIO = -1), luôn bật
    if (MODBUS_SWITCH_GPIO < 0)
    {
        return true;
    }

    // Đọc GPIO level
    int level = gpio_get_level(MODBUS_SWITCH_GPIO);

    // Trả về true nếu GPIO level khớp với active level
    if (MODBUS_SWITCH_ACTIVE_HIGH)
    {
        return (level == 1);
    }
    else
    {
        return (level == 0);
    }
}

// Task đọc tất cả thông số từ cả 2 slave mỗi 500ms
static void modbus_read_all_task(void *arg)
{
    measurement_t m;
    TickType_t last_wake_time = xTaskGetTickCount();
    const int READ_INTERVAL_MS = 1000; // Đọc mỗi 1000ms
    bool was_enabled = false;          // Trạng thái switch lần trước

    // Delay ban đầu để đảm bảo Modbus stack đã sẵn sàng
    vTaskDelay(pdMS_TO_TICKS(1000));

    while (1)
    {
        // Kiểm tra switch trước khi đọc
        bool switch_enabled = is_modbus_switch_enabled();

        if (switch_enabled)
        {
            // Switch bật -> đọc Modbus
            if (!was_enabled)
            {
                ESP_LOGI(TAG, "Modbus switch enabled - starting Modbus reading");
                was_enabled = true;
            }

            memset(&m, 0, sizeof(measurement_t));
            m.ts_ms = time_utils_get_timestamp_ms();

            // Đọc tất cả thông số từ cả 2 slave
            esp_err_t rc = mb_master_read_measurement(&m);

            if (rc == ESP_OK)
            {
                // Bật LED Modbus reading khi đọc thành công (active-low)
                if (LED_MODBUS_READING_GPIO >= 0)
                {
                    gpio_set_level(LED_MODBUS_READING_GPIO, 0);
                }
                // Xử lý và gửi dữ liệu (non-blocking, chỉ đưa vào queue)
                process_and_send_data(&m);
            }
            else
            {
                // Tắt LED Modbus reading khi đọc thất bại (active-low)
                if (LED_MODBUS_READING_GPIO >= 0)
                {
                    gpio_set_level(LED_MODBUS_READING_GPIO, 1);
                }
                ESP_LOGE(TAG, "Modbus read all failed: 0x%x", rc);
            }
        }
        else
        {
            // Switch tắt -> không đọc Modbus
            if (was_enabled)
            {
                ESP_LOGI(TAG, "Modbus switch disabled - stopping Modbus reading");
                was_enabled = false;
            }
            // Tắt LED Modbus reading khi switch tắt (active-low)
            if (LED_MODBUS_READING_GPIO >= 0)
            {
                gpio_set_level(LED_MODBUS_READING_GPIO, 1);
            }
            // Chỉ delay, không đọc gì cả
        }

        vTaskDelayUntil(&last_wake_time, pdMS_TO_TICKS(READ_INTERVAL_MS));
    }
}

// Khởi tạo GPIO cho LED WiFi
static void wifi_led_init(void)
{
    if (LED_WIFI_GPIO >= 0)
    {
        gpio_reset_pin(LED_WIFI_GPIO);
        gpio_set_direction(LED_WIFI_GPIO, GPIO_MODE_OUTPUT);
        gpio_set_level(LED_WIFI_GPIO, 1); // Tắt LED ban đầu (active-low)
        ESP_LOGI(TAG, "WiFi LED GPIO %d initialized", LED_WIFI_GPIO);
    }
}

// Khởi tạo GPIO cho LED Modbus reading
static void modbus_led_init(void)
{
    if (LED_MODBUS_READING_GPIO >= 0)
    {
        gpio_reset_pin(LED_MODBUS_READING_GPIO);
        gpio_set_direction(LED_MODBUS_READING_GPIO, GPIO_MODE_OUTPUT);
        gpio_set_level(LED_MODBUS_READING_GPIO, 1); // Tắt LED ban đầu (active-low)
        ESP_LOGI(TAG, "Modbus Reading LED GPIO %d initialized", LED_MODBUS_READING_GPIO);
    }
}

// Khởi tạo GPIO cho switch điều khiển Modbus
static void modbus_switch_init(void)
{
    if (MODBUS_SWITCH_GPIO >= 0)
    {
        gpio_reset_pin(MODBUS_SWITCH_GPIO);
        // Cấu hình GPIO input với pull-up (nếu active-low) hoặc pull-down (nếu active-high)
        uint64_t pin_mask = 1ULL << MODBUS_SWITCH_GPIO;
        gpio_config_t io_conf = {
            .intr_type = GPIO_INTR_DISABLE,
            .mode = GPIO_MODE_INPUT,
            .pin_bit_mask = pin_mask,
            .pull_down_en = MODBUS_SWITCH_ACTIVE_HIGH ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE,
            .pull_up_en = MODBUS_SWITCH_ACTIVE_HIGH ? GPIO_PULLUP_DISABLE : GPIO_PULLUP_ENABLE,
        };
        gpio_config(&io_conf);
        ESP_LOGI(TAG, "Modbus enable switch GPIO %d initialized (active %s)",
                 MODBUS_SWITCH_GPIO, MODBUS_SWITCH_ACTIVE_HIGH ? "HIGH" : "LOW");
    }
    else
    {
        ESP_LOGI(TAG, "Modbus enable switch disabled (GPIO = -1), Modbus will always be enabled");
    }
}

static void wifi_led_set_connected(bool connected)
{
    if (LED_WIFI_GPIO >= 0)
    {
        gpio_set_level(LED_WIFI_GPIO, connected ? 0 : 1); // active-low: 0 = ON, 1 = OFF
    }
}

// Task để xử lý WiFi reconnect với delay để tránh xung đột với SD card
static void wifi_reconnect_task(void *arg)
{
    int64_t last_reconnect_time = 0;

    while (1)
    {
        bool reconnect_pending = get_wifi_reconnect_pending();
        bool wifi_status = get_wifi_ok();

        if (reconnect_pending && !wifi_status)
        {
            int64_t now = esp_timer_get_time() / 1000; // ms

            // Kiểm tra thời gian từ lần reconnect cuối cùng
            int64_t time_since_last_reconnect = now - last_reconnect_time;

            if (time_since_last_reconnect >= MIN_WIFI_RECONNECT_INTERVAL_MS)
            {
                // Đã đủ thời gian, có thể reconnect
                ESP_LOGW(TAG, "WiFi disconnected, attempting to reconnect (delay: %d ms)...", wifi_reconnect_delay_ms);

                // Delay trước khi reconnect để tránh xung đột với SD card
                vTaskDelay(pdMS_TO_TICKS(wifi_reconnect_delay_ms));

                // Tự động kết nối lại WiFi
                esp_err_t ret = esp_wifi_connect();
                if (ret != ESP_OK)
                {
                    ESP_LOGE(TAG, "esp_wifi_connect failed: %s", esp_err_to_name(ret));
                    // Tăng delay cho lần tiếp theo (exponential backoff)
                    if (state_mutex)
                    {
                        xSemaphoreTake(state_mutex, portMAX_DELAY);
                        wifi_reconnect_delay_ms = (wifi_reconnect_delay_ms * 2 > MAX_WIFI_RECONNECT_DELAY_MS) ? MAX_WIFI_RECONNECT_DELAY_MS : wifi_reconnect_delay_ms * 2;
                        xSemaphoreGive(state_mutex);
                    }
                }
                else
                {
                    // Reset delay về giá trị ban đầu khi reconnect thành công
                    if (state_mutex)
                    {
                        xSemaphoreTake(state_mutex, portMAX_DELAY);
                        wifi_reconnect_delay_ms = MIN_WIFI_RECONNECT_INTERVAL_MS;
                        xSemaphoreGive(state_mutex);
                    }
                }

                last_reconnect_time = esp_timer_get_time() / 1000;
                set_wifi_reconnect_pending(false); // Reset flag
            }
            else
            {
                // Chưa đủ thời gian, đợi thêm
                int64_t remaining_delay = MIN_WIFI_RECONNECT_INTERVAL_MS - time_since_last_reconnect;
                ESP_LOGW(TAG, "WiFi reconnect throttled, waiting %lld ms more (to avoid SD card conflict)...", remaining_delay);
                vTaskDelay(pdMS_TO_TICKS(remaining_delay));
            }
        }
        else
        {
            // Không có reconnect pending, sleep
            vTaskDelay(pdMS_TO_TICKS(500)); // Check mỗi 500ms
        }
    }
}

static void wifi_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED)
    {
        set_wifi_ok(false);
        wifi_led_set_connected(false); // Cập nhật LED WiFi
        ESP_LOGW(TAG, "WiFi disconnected");

        // Set flag để task reconnect xử lý (không reconnect ngay lập tức)
        set_wifi_reconnect_pending(true);
    }
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP)
    {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        set_wifi_ok(true);
        wifi_led_set_connected(true); // Cập nhật LED WiFi
        ESP_LOGI(TAG, "WiFi connected! IP: " IPSTR, IP2STR(&event->ip_info.ip));

        // Reset reconnect delay và flag khi kết nối thành công
        if (state_mutex)
        {
            xSemaphoreTake(state_mutex, portMAX_DELAY);
            wifi_reconnect_delay_ms = MIN_WIFI_RECONNECT_INTERVAL_MS;
            wifi_reconnect_pending = false;
            xSemaphoreGive(state_mutex);
        }
    }
}

static void wifi_init(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_handler, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_handler, NULL);

    wifi_config_t sta_cfg = {
        .sta = {
            .threshold.authmode = WIFI_AUTH_WPA2_PSK,
            .pmf_cfg = {
                .capable = true,
                .required = false}}};
    strcpy((char *)sta_cfg.sta.ssid, CONFIG_WIFI_SSID);
    strcpy((char *)sta_cfg.sta.password, CONFIG_WIFI_PASS);

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg));
    // Bật chế độ tự động reconnect
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_connect());
}

void app_main(void)
{
    // FIX: Tạo mutex để bảo vệ các biến global
    state_mutex = xSemaphoreCreateMutex();
    if (state_mutex == NULL)
    {
        ESP_LOGE(TAG, "Failed to create state mutex");
        return;
    }

    // Tạo mutex để bảo vệ shared data (modbus)
    s_data_mutex = xSemaphoreCreateMutex();
    if (s_data_mutex == NULL)
    {
        ESP_LOGE(TAG, "Failed to create data mutex");
        return;
    }

    // Khởi tạo LED GPIO cho WiFi
    wifi_led_init();

    // Khởi tạo LED GPIO cho Modbus reading
    modbus_led_init();

    // Khởi tạo GPIO cho switch điều khiển Modbus
    modbus_switch_init();

    // Init NVS (WiFi)
    ESP_ERROR_CHECK(nvs_flash_init());
    wifi_init();
    // Init Modbus Master
    ESP_ERROR_CHECK(mb_master_init());

    // Tạo task để xử lý WiFi reconnect với throttling (priority thấp hơn SD và Modbus)
    xTaskCreate(wifi_reconnect_task, "wifi_reconnect", 4096, NULL, 3, NULL);
    // Tạo task đọc tất cả thông số Modbus mỗi 500ms (priority cao nhất)
    xTaskCreate(modbus_read_all_task, "modbus_read_all", 4096, NULL, 6, NULL);

    ESP_LOGI(TAG, "Modbus sampling task created: Read all parameters every 500ms");

    // Main task chỉ chạy vô hạn (các task khác đã xử lý Modbus)
    while (1)
    {
        vTaskDelay(pdMS_TO_TICKS(10000)); // Main task sleep
    }
};
