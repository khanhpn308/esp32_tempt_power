#include <string.h>
#include <inttypes.h>
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "esp_log.h"
#include "esp_err.h"
#include "esp_timer.h"

#include "driver/uart.h"

#include "esp_modbus_common.h"
#include "esp_modbus_master.h"

#include "modbus_params.h"

// LƯU Ý: Các lỗi dạng:
//   "GPIO isr service is not installed" / "sdspi_host: gpio_isr_handle_add failed"
// xuất phát từ phần khởi SD qua SPI (sdlogger). File này (mb_master.c) không gọi
// gpio_install_isr_service() hay thao tác trực tiếp với SPI/SD, nên không phải
// nguyên nhân của lỗi trên. Nếu gặp lỗi đó, kiểm tra sdlogger_init() / SPI init.

#include "sdkconfig.h"
#include "mb_master.h"      // header mình vừa sửa
#include "json_utils.h"     // measurement_t
#include "time_utils.h"     // time_utils_get_timestamp_ms
#include <string.h>

// ====== Tham số từ Kconfig ======
#define MB_SLAVE1_GROUP1_INTERVAL_MS  CONFIG_MB_SLAVE1_GROUP1_INTERVAL_MS
#define MB_SLAVE1_GROUP2_INTERVAL_MS  CONFIG_MB_SLAVE1_GROUP2_INTERVAL_MS
#define MB_SLAVE1_GROUP3_INTERVAL_MS  CONFIG_MB_SLAVE1_GROUP3_INTERVAL_MS
#define MB_SLAVE1_GROUP4_INTERVAL_MS  CONFIG_MB_SLAVE1_GROUP4_INTERVAL_MS
#define MB_SLAVE2_INTERVAL_MS  CONFIG_MB_SLAVE2_SAMPLE_INTERVAL_MS

static const char *TAG = "MB_MASTER";

// ================== KHAI BÁO THAM SỐ TỪ MENUCONFIG ==================

#define MB_PORT_NUM         (CONFIG_MB_UART_PORT_NUM)
#define MB_BAUDRATE         (CONFIG_MB_UART_BAUD_RATE)

#define MB_TXD_GPIO         (CONFIG_MB_UART_TXD)
#define MB_RXD_GPIO         (CONFIG_MB_UART_RXD)
#define MB_RTS_GPIO         (CONFIG_MB_UART_RTS)

#define HOLD_OFFSET(field)  ((uint16_t)(offsetof(holding_reg_params_t,  field) + 1))
#define INPUT_OFFSET(field) ((uint16_t)(offsetof(input_reg_params_t,    field) + 1))
#define COIL_OFFSET(field)  ((uint16_t)(offsetof(coil_reg_params_t,     field) + 1))
#define DISCR_OFFSET(field) ((uint16_t)(offsetof(discrete_reg_params_t, field) + 1))

#define STR(s)  ((const char*)(s))
#define OPTS(min_val, max_val, step_val) { .opt1 = (min_val), .opt2 = (max_val), .opt3 = (step_val) }


// Địa chỉ slave mặc định (có thể cho vào Kconfig nếu muốn)
enum { MB_DEVICE_ADDR1 = 1, MB_DEVICE_ADDR2 = 2 };

holding_reg_params_t  holding_reg_params  = (holding_reg_params_t){0};
input_reg_params_t    input_reg_params    = (input_reg_params_t){0};
coil_reg_params_t     coil_reg_params     = (coil_reg_params_t){0};
discrete_reg_params_t discrete_reg_params = (discrete_reg_params_t){0};

// ================== Power meter descriptor (decimal) ==================
#ifndef METER_USE_HOLDING
#define METER_USE_HOLDING 0
#endif
#if METER_USE_HOLDING
  #define METER_MBTYPE  MB_PARAM_HOLDING
  #define REG_OFFSET(x) HOLD_OFFSET(x)
#else
  #define METER_MBTYPE  MB_PARAM_INPUT
  #define REG_OFFSET(x) INPUT_OFFSET(x)
#endif

// Định nghĩa CID cho Data Dictionary
enum {
    // --- Power meter (slave 1) ---
    CID_UA = 0, CID_UB, CID_UC,
    CID_IA, CID_IB, CID_IC,
    CID_P_TOT, CID_PA, CID_PB, CID_PC,
    CID_Q_TOT, CID_QA, CID_QB, CID_QC,
    CID_PF_A, CID_PF_B, CID_PF_C,
    CID_FREQ,
    CID_EA_TOT, CID_ER_TOT,

    // --- Optional: Temperature controller PV (slave 2, Holding U32 x10) ---
    CID_TEMP_PV_H0,   // start=0
    CID_TEMP_PV_H1,   // start=1

    CID_COUNT
};

// ================== DATA DICTIONARY CHO MODBUS MASTER ==================

// Cấu hình 2 tham số dạng float 32-bit, mỗi tham số chiếm 2 thanh ghi (2 x 16-bit)
// Giả sử slave mapping:
//   - Voltage:     Input Register 0..1
//   - Temperature: Input Register 2..3
// Em chỉnh lại mb_reg_start, mb_param_type, mb_param_units cho đúng cảm biến thực tế.

const mb_parameter_descriptor_t device_parameters[] = {
    // Voltage (V) – float32, 2 regs mỗi giá trị, công tơ dùng CDAB
    // Dùng PARAM_TYPE_FLOAT vì mbc_master_get_parameter_with không hỗ trợ FLOAT_CDAB khi đọc
    // Sẽ xử lý byte order thủ công sau khi đọc
    { CID_UA, STR("U_A"), STR("V"), MB_DEVICE_ADDR1, METER_MBTYPE, 0,  2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_UB, STR("U_B"), STR("V"), MB_DEVICE_ADDR1, METER_MBTYPE, 2,  2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_UC, STR("U_C"), STR("V"), MB_DEVICE_ADDR1, METER_MBTYPE, 4,  2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },

    // Line current (A)
    { CID_IA, STR("I_A"), STR("A"), MB_DEVICE_ADDR1, METER_MBTYPE, 8,  2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_IB, STR("I_B"), STR("A"), MB_DEVICE_ADDR1, METER_MBTYPE, 10, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_IC, STR("I_C"), STR("A"), MB_DEVICE_ADDR1, METER_MBTYPE, 12, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },

    // Active power
    { CID_P_TOT, STR("P_TOT"), STR("KWh"), MB_DEVICE_ADDR1, METER_MBTYPE, 16, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_PA,    STR("P_A"),   STR("KWh"), MB_DEVICE_ADDR1, METER_MBTYPE, 18, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_PB,    STR("P_B"),   STR("KWh"), MB_DEVICE_ADDR1, METER_MBTYPE, 20, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_PC,    STR("P_C"),   STR("KWh"), MB_DEVICE_ADDR1, METER_MBTYPE, 22, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },

    // Reactive power (Var)
    { CID_Q_TOT, STR("Q_TOT"), STR("KWh"), MB_DEVICE_ADDR1, METER_MBTYPE, 24, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_QA,    STR("Q_A"),   STR("Var"), MB_DEVICE_ADDR1, METER_MBTYPE, 26, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_QB,    STR("Q_B"),   STR("Var"), MB_DEVICE_ADDR1, METER_MBTYPE, 28, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_QC,    STR("Q_C"),   STR("Var"), MB_DEVICE_ADDR1, METER_MBTYPE, 30, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },

    // Power factor
    { CID_PF_A,  STR("PF_A"),  STR(""),    MB_DEVICE_ADDR1, METER_MBTYPE, 42, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_PF_B,  STR("PF_B"),  STR(""),    MB_DEVICE_ADDR1, METER_MBTYPE, 44, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_PF_C,  STR("PF_C"),  STR(""),    MB_DEVICE_ADDR1, METER_MBTYPE, 46, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },

    // Frequency
    { CID_FREQ,  STR("Freq"),  STR("Hz"),  MB_DEVICE_ADDR1, METER_MBTYPE, 54, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },

    // Energy totals
    { CID_EA_TOT, STR("E_active_total"),   STR("KWh"), MB_DEVICE_ADDR1, METER_MBTYPE, 256,  2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },
    { CID_ER_TOT, STR("E_reactive_total"), STR("KWh"), MB_DEVICE_ADDR1, METER_MBTYPE, 1024, 2, REG_OFFSET(input_data0), PARAM_TYPE_FLOAT, 4, OPTS(0,0,0), PAR_PERMS_READ },

    // -------- Temperature PV (optional) – Holding U32 x10 --------
    { CID_TEMP_PV_H0, STR("TempPV@H0"), STR("°C"),
      MB_DEVICE_ADDR2, MB_PARAM_HOLDING, 0, 2,
      HOLD_OFFSET(holding_data0), PARAM_TYPE_U32, 4, OPTS(0,0,1), PAR_PERMS_READ },

    /*{ CID_TEMP_PV_H1, STR("TempPV@H1"), STR("°C"),
      MB_DEVICE_ADDR2, MB_PARAM_HOLDING, 1, 2,
      HOLD_OFFSET(holding_data0), PARAM_TYPE_U32, 4, OPTS(0,0,1), PAR_PERMS_READ },*/
};

static const uint16_t num_device_parameters =
        sizeof(device_parameters) / sizeof(device_parameters[0]);

// Handle của esp-modbus master
static void *s_mb_handle = NULL;

// Mutex để bảo vệ các thao tác Modbus (RTU half-duplex chỉ cho phép 1 request tại một thời điểm)
static SemaphoreHandle_t s_mb_mutex = NULL;


// ================== HÀM INIT MASTER ==================

esp_err_t mb_master_init(void)
{
    esp_err_t err;

    // 1) Cấu hình tham số UART cho esp-modbus (theo ví dụ chạy được)
    mb_communication_info_t comm = {
        .ser_opts.port = MB_PORT_NUM,
        .ser_opts.mode = MB_RTU,
        .ser_opts.baudrate = MB_BAUDRATE,
        .ser_opts.parity = MB_PARITY_NONE,
        .ser_opts.uid = 0,
        .ser_opts.response_tout_ms = 1000,  // Giảm timeout xuống 1000ms để tránh interrupt watchdog timeout
        .ser_opts.data_bits = UART_DATA_8_BITS,
        .ser_opts.stop_bits = UART_STOP_BITS_1
    };

    // 2) Khởi tạo modbus master controller và lấy handle
    err = mbc_master_create_serial(&comm, &s_mb_handle);
    if (err != ESP_OK || s_mb_handle == NULL) {
        ESP_LOGE(TAG, "mbc_master_create_serial failed, err=0x%x", err);
        return err != ESP_OK ? err : ESP_FAIL;
    }

    // 3) Gán chân UART cho HAL (TX, RX, RTS)
    ESP_ERROR_CHECK(uart_set_pin(MB_PORT_NUM,
                                 MB_TXD_GPIO,
                                 MB_RXD_GPIO,
                                 MB_RTS_GPIO,
                                 UART_PIN_NO_CHANGE));

    // 4) Chuyển UART sang chế độ RS485 half-duplex
    ESP_ERROR_CHECK(uart_set_mode(MB_PORT_NUM, UART_MODE_RS485_HALF_DUPLEX));

    // 5) Gán Data Dictionary (phải set trước khi start để tránh lỗi "descriptor table size is incorrect")
    err = mbc_master_set_descriptor(s_mb_handle, &device_parameters[0], num_device_parameters);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mbc_master_set_descriptor failed, err=0x%x", err);
        return err;
    }

    // 6) Start Modbus stack (sau khi đã set descriptor)
    err = mbc_master_start(s_mb_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mbc_master_start failed, err=0x%x", err);
        return err;
    }

    // 7) Tạo mutex để bảo vệ các thao tác Modbus (RTU half-duplex)
    s_mb_mutex = xSemaphoreCreateMutex();
    if (s_mb_mutex == NULL) {
        ESP_LOGE(TAG, "Failed to create Modbus mutex");
        return ESP_ERR_NO_MEM;
    }

    // 8) Delay sau khi start Modbus stack để đảm bảo stack đã sẵn sàng
    vTaskDelay(pdMS_TO_TICKS(500));

    ESP_LOGI(TAG, "Modbus master đã khởi động: UART%d TXD=%d RXD=%d RTS=%d, %d bps",
             MB_PORT_NUM, MB_TXD_GPIO, MB_RXD_GPIO, MB_RTS_GPIO, MB_BAUDRATE);

    return ESP_OK;
}
 
// ================== HÀM ĐỌC 1 LẦN DỮ LIỆU ==================

// Helper function để chuyển đổi float từ CDAB byte order
// CDAB: bytes [C D A B] -> float từ [A B C D]
static float convert_float_cdab(const uint8_t *buf)
{
    uint8_t converted[4];
    // CDAB: đảo byte 0-1 và 2-3
    converted[0] = buf[2];  // A
    converted[1] = buf[3];  // B
    converted[2] = buf[0];  // C
    converted[3] = buf[1];  // D
    float result;
    memcpy(&result, converted, sizeof(float));
    return result;
}

// Helper function để đọc một CID, log giá trị và lưu vào measurement_t (tối ưu: chỉ đọc 1 lần)
static esp_err_t read_cid_with_log_and_save(uint16_t cid, const char *name, const char *unit, 
                                              measurement_t *out, uint32_t valid_flag, float *value_ptr)
{
    const mb_parameter_descriptor_t *param = NULL;
    uint8_t type = 0;
    uint8_t buf[8] = {0}; // Tăng buffer để hỗ trợ cả float và U32
    esp_err_t err;

    // Kiểm tra Modbus handle trước khi sử dụng
    if (s_mb_handle == NULL) {
        ESP_LOGE(TAG, "  %s: Modbus handle is NULL", name);
        return ESP_ERR_INVALID_STATE;
    }

    // Lấy mutex trước khi đọc Modbus (timeout ngắn hơn để tránh block)
    if (xSemaphoreTake(s_mb_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        ESP_LOGW(TAG, "  %s: Failed to take Modbus mutex", name);
        return ESP_ERR_TIMEOUT;
    }

    err = mbc_master_get_cid_info(s_mb_handle, cid, &param);
    if ((err != ESP_OK) || !param) {
        xSemaphoreGive(s_mb_mutex);
        ESP_LOGW(TAG, "  %s: Failed to get CID info, err=0x%x", name, err);
        return err;
    }

    // Log thông tin để debug
    ESP_LOGD(TAG, "  %s: Reading CID=%d, slave=%d, reg=%d, type=%d", 
             name, param->cid, param->mb_slave_addr, param->mb_reg_start, param->param_type);

    // Đọc giá trị với retry (giảm số lần retry để tránh block quá lâu)
    const int max_retries = 2;  // Giảm từ 3 xuống 2 để nhanh hơn
    int attempt = 0;
    do {
        ESP_LOGD(TAG, "  %s: Attempt %d/%d", name, attempt + 1, max_retries);
        err = mbc_master_get_parameter_with(s_mb_handle, param->cid, param->mb_slave_addr, buf, &type);
        if (err == ESP_OK) {
            ESP_LOGD(TAG, "  %s: Read successful", name);
            break;
        }
        if (err == ESP_ERR_TIMEOUT) {
            ESP_LOGD(TAG, "  %s: Timeout on attempt %d, retrying...", name, attempt + 1);
            // Delay ngắn trước khi retry
            vTaskDelay(pdMS_TO_TICKS(50));  // Giảm delay xuống 50ms
        } else {
            ESP_LOGW(TAG, "  %s: Error 0x%x on attempt %d", name, err, attempt + 1);
            break;
        }
        attempt++;
    } while (attempt < max_retries);

    // Giải phóng mutex ngay sau khi đọc xong
    xSemaphoreGive(s_mb_mutex);
    
    // Delay ngắn sau khi giải phóng mutex để bus Modbus có thời gian ổn định
    // Giảm delay để tránh watchdog timeout (từ 100ms xuống 20ms)
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(20));  // Delay ngắn 20ms sau khi đọc thành công
    } else {
        vTaskDelay(pdMS_TO_TICKS(50));  // Delay 50ms sau khi đọc thất bại
    }

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "  %s: Read failed, err=0x%x", name, err);
        return err;
    }

    // Xử lý giá trị tùy theo loại và lưu vào measurement_t
    if (param->param_type == PARAM_TYPE_FLOAT) {
        // Xử lý byte order CDAB cho công tơ điện
        float value = convert_float_cdab(buf);
        ESP_LOGI(TAG, "  %s: %.3f %s (slave=%d, reg=%d)", name, value, unit, 
                 param->mb_slave_addr, param->mb_reg_start);
        if (out && value_ptr) {
            *value_ptr = value;
            out->valid_flags |= valid_flag;
        }
    } else if (param->param_type == PARAM_TYPE_U32) {
        uint32_t value;
        memcpy(&value, buf, sizeof(uint32_t));
        // Xử lý byte order cho U32: swap high và low 16-bit (đã xác nhận đúng)
        uint32_t value_swapped = ((value & 0xFFFF0000) >> 16) | ((value & 0x0000FFFF) << 16);
        ESP_LOGI(TAG, "  %s: %.1f %s (slave=%d, reg=%d)", name,
                 (float)value_swapped, unit,
                 param->mb_slave_addr, param->mb_reg_start);
        if (out && value_ptr) {
            *value_ptr = (float)value_swapped;
            out->valid_flags |= valid_flag;
        }
    } else {
        ESP_LOGI(TAG, "  %s: [raw data] (slave=%d, reg=%d, type=%d)", name,
                 param->mb_slave_addr, param->mb_reg_start, param->param_type);
    }

    return ESP_OK;
}


// Đọc từ Slave 1 (Power Meter) - tất cả thông số
esp_err_t mb_master_read_slave1(measurement_t *out)
{
    if (!out) {
        return ESP_ERR_INVALID_ARG;
    }

    // Kiểm tra Modbus handle trước khi đọc
    if (s_mb_handle == NULL) {
        ESP_LOGE(TAG, "Modbus handle is NULL, cannot read");
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "========== Đọc Slave 1 (Power Meter) - Tất cả thông số ==========");
    
    // Điện áp 3 pha
    read_cid_with_log_and_save(CID_UA, "U_A", "V", out, MEAS_VALID_U_A, &out->u_a);
    read_cid_with_log_and_save(CID_UB, "U_B", "V", out, MEAS_VALID_U_B, &out->u_b);
    read_cid_with_log_and_save(CID_UC, "U_C", "V", out, MEAS_VALID_U_C, &out->u_c);

    // Dòng điện 3 pha
    read_cid_with_log_and_save(CID_IA, "I_A", "A", out, MEAS_VALID_I_A, &out->i_a);
    read_cid_with_log_and_save(CID_IB, "I_B", "A", out, MEAS_VALID_I_B, &out->i_b);
    read_cid_with_log_and_save(CID_IC, "I_C", "A", out, MEAS_VALID_I_C, &out->i_c);

    // Công suất tác dụng
    read_cid_with_log_and_save(CID_P_TOT, "P_TOT", "kW", out, MEAS_VALID_P_TOT, &out->p_tot);
    read_cid_with_log_and_save(CID_PA, "P_A", "kW", out, MEAS_VALID_P_A, &out->p_a);
    read_cid_with_log_and_save(CID_PB, "P_B", "kW", out, MEAS_VALID_P_B, &out->p_b);
    read_cid_with_log_and_save(CID_PC, "P_C", "kW", out, MEAS_VALID_P_C, &out->p_c);

    // Công suất phản kháng
    read_cid_with_log_and_save(CID_Q_TOT, "Q_TOT", "kVar", out, MEAS_VALID_Q_TOT, &out->q_tot);
    read_cid_with_log_and_save(CID_QA, "Q_A", "kVar", out, MEAS_VALID_Q_A, &out->q_a);
    read_cid_with_log_and_save(CID_QB, "Q_B", "kVar", out, MEAS_VALID_Q_B, &out->q_b);
    read_cid_with_log_and_save(CID_QC, "Q_C", "kVar", out, MEAS_VALID_Q_C, &out->q_c);

    // Hệ số công suất
    read_cid_with_log_and_save(CID_PF_A, "PF_A", "", out, MEAS_VALID_PF_A, &out->pf_a);
    read_cid_with_log_and_save(CID_PF_B, "PF_B", "", out, MEAS_VALID_PF_B, &out->pf_b);
    read_cid_with_log_and_save(CID_PF_C, "PF_C", "", out, MEAS_VALID_PF_C, &out->pf_c);

    // Tần số
    read_cid_with_log_and_save(CID_FREQ, "Freq", "Hz", out, MEAS_VALID_FREQ, &out->freq);

    // Năng lượng
    read_cid_with_log_and_save(CID_EA_TOT, "E_active_total", "kWh", out, MEAS_VALID_E_ACTIVE, &out->e_active_total);
    read_cid_with_log_and_save(CID_ER_TOT, "E_reactive_total", "kWh", out, MEAS_VALID_E_REACTIVE, &out->e_reactive_total);

    ESP_LOGI(TAG, "================================================");
    return ESP_OK;
}

// Đọc từ Slave 2 (Temperature Controller)
esp_err_t mb_master_read_slave2(measurement_t *out)
{
    if (!out) {
        return ESP_ERR_INVALID_ARG;
    }

    ESP_LOGI(TAG, "========== Đọc Slave 2 (Temperature) ==========");

    // Đọc và log nhiệt độ
    ESP_LOGI(TAG, "--- Nhiệt độ (°C) ---");
    read_cid_with_log_and_save(CID_TEMP_PV_H0, "TempPV@H0", "°C", out, MEAS_VALID_TEMP, &out->temperature);

    ESP_LOGI(TAG, "================================================");
    return ESP_OK;
}

// Đọc tất cả từ cả 2 slave (giữ nguyên để tương thích)
esp_err_t mb_master_read_measurement(measurement_t *out)
{
    if (!out) {
        return ESP_ERR_INVALID_ARG;
    }

    // Kiểm tra Modbus handle trước khi đọc
    if (s_mb_handle == NULL) {
        ESP_LOGE(TAG, "Modbus handle is NULL, cannot read measurement");
        return ESP_ERR_INVALID_STATE;
    }

    // Kiểm tra mutex có tồn tại không
    if (s_mb_mutex == NULL) {
        ESP_LOGE(TAG, "Modbus mutex is NULL, cannot read measurement");
        return ESP_ERR_INVALID_STATE;
    }

    // Khởi tạo cấu trúc
    memset(out, 0, sizeof(measurement_t));
    // Sử dụng Unix timestamp (milliseconds since epoch) thay vì milliseconds từ boot
    out->ts_ms = time_utils_get_timestamp_ms();

    // Đọc từ Slave 1
    esp_err_t err1 = mb_master_read_slave1(out);
    
    // Đọc từ Slave 2
    esp_err_t err2 = mb_master_read_slave2(out);

    ESP_LOGI(TAG, "Đã đọc %d thông số thành công", __builtin_popcount(out->valid_flags));

    // Trả về OK nếu ít nhất một slave đọc thành công
    return (err1 == ESP_OK || err2 == ESP_OK) ? ESP_OK : ESP_FAIL;
}
