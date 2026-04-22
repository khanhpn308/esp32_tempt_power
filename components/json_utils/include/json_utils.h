#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint64_t ts_ms;
    
    // Điện áp 3 pha (V)
    float u_a, u_b, u_c;
    
    // Dòng điện 3 pha (A)
    float i_a, i_b, i_c;
    
    // Công suất tác dụng (kW)
    float p_tot, p_a, p_b, p_c;
    
    // Công suất phản kháng (kVar)
    float q_tot, q_a, q_b, q_c;
    
    // Hệ số công suất
    float pf_a, pf_b, pf_c;
    
    // Tần số (Hz)
    float freq;
    
    // Năng lượng (kWh)
    float e_active_total, e_reactive_total;
    
    // Nhiệt độ (°C)
    float temperature;
    
    // Flags để đánh dấu thông số nào đã đọc thành công
    uint32_t valid_flags;  // Bit mask: bit 0=U_A, bit 1=U_B, ...
} measurement_t;

// Flags để đánh dấu thông số hợp lệ
#define MEAS_VALID_U_A          (1U << 0)
#define MEAS_VALID_U_B          (1U << 1)
#define MEAS_VALID_U_C          (1U << 2)
#define MEAS_VALID_I_A          (1U << 3)
#define MEAS_VALID_I_B          (1U << 4)
#define MEAS_VALID_I_C          (1U << 5)
#define MEAS_VALID_P_TOT        (1U << 6)
#define MEAS_VALID_P_A          (1U << 7)
#define MEAS_VALID_P_B          (1U << 8)
#define MEAS_VALID_P_C          (1U << 9)
#define MEAS_VALID_Q_TOT        (1U << 10)
#define MEAS_VALID_Q_A          (1U << 11)
#define MEAS_VALID_Q_B          (1U << 12)
#define MEAS_VALID_Q_C          (1U << 13)
#define MEAS_VALID_PF_A         (1U << 14)
#define MEAS_VALID_PF_B         (1U << 15)
#define MEAS_VALID_PF_C         (1U << 16)
#define MEAS_VALID_FREQ         (1U << 17)
#define MEAS_VALID_E_ACTIVE     (1U << 18)
#define MEAS_VALID_E_REACTIVE   (1U << 19)
#define MEAS_VALID_TEMP         (1U << 20)

// Cấu trúc lưu dữ liệu vibration từ ESP32 node
typedef struct {
    bool valid;              // Có dữ liệu hợp lệ không
    uint64_t ts_ms;          // Timestamp
    char node_id[16];        // ID của node
    char motor_id[16];       // ID của motor
    float fs_hz;             // Tần số lấy mẫu
    uint16_t n_samples;      // Số mẫu
    float ax_rms;            // RMS trục X
    float ay_rms;            // RMS trục Y
    float az_rms;            // RMS trục Z
    float vib_rms;           // RMS tổng thể
    float vib_peak;          // Peak value
    float crest_factor;      // Crest factor
    float kurtosis;          // Kurtosis
} vibration_data_t;

void build_json(const measurement_t *m, char *out, int out_len);
void build_combined_json(const measurement_t *modbus_data, const vibration_data_t *vib_data, char *out, int out_len);
