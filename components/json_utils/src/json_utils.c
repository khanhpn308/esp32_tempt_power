#include "json_utils.h"
#include "time_utils.h"
#include "esp_err.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

void build_json(const measurement_t *m, char *out, int out_len)
{
    // Tạo JSON với tất cả thông số có sẵn
    int pos = 0;
    pos += snprintf(out + pos, out_len - pos, "{\"ts\":%lld", (long long)m->ts_ms);
    
    // Kiểm tra xem timestamp có chính xác không
    bool time_synced = time_utils_is_synchronized();
    if (!time_synced && m->ts_ms == 0) {
        // Chưa từng sync, timestamp = 0
        pos += snprintf(out + pos, out_len - pos, ",\"time_sync\":false");
    } else if (!time_synced && m->ts_ms > 0) {
        // Đã sync trước đó nhưng WiFi mất, đang dùng fallback (ước tính)
        pos += snprintf(out + pos, out_len - pos, ",\"time_sync\":false,\"time_estimated\":true");
    }
    
    // Thêm datetime string nếu timestamp hợp lệ (> 0)
    if (m->ts_ms > 0) {
        time_t timestamp = (time_t)(m->ts_ms / 1000);
        char datetime_str[32];
        if (time_utils_format_datetime(timestamp, datetime_str, sizeof(datetime_str)) == ESP_OK) {
            pos += snprintf(out + pos, out_len - pos, ",\"datetime\":\"%s\"", datetime_str);
        }
    }
    
    // Điện áp 3 pha - luôn thêm vào JSON, null nếu không đọc được
    if (m->valid_flags & MEAS_VALID_U_A) {
        pos += snprintf(out + pos, out_len - pos, ",\"u_a\":%.2f", m->u_a);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"u_a\":null");
    }
    if (m->valid_flags & MEAS_VALID_U_B) {
        pos += snprintf(out + pos, out_len - pos, ",\"u_b\":%.2f", m->u_b);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"u_b\":null");
    }
    if (m->valid_flags & MEAS_VALID_U_C) {
        pos += snprintf(out + pos, out_len - pos, ",\"u_c\":%.2f", m->u_c);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"u_c\":null");
    }
    
    // Dòng điện 3 pha - luôn thêm vào JSON, null nếu không đọc được
    if (m->valid_flags & MEAS_VALID_I_A) {
        pos += snprintf(out + pos, out_len - pos, ",\"i_a\":%.2f", m->i_a);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"i_a\":null");
    }
    if (m->valid_flags & MEAS_VALID_I_B) {
        pos += snprintf(out + pos, out_len - pos, ",\"i_b\":%.2f", m->i_b);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"i_b\":null");
    }
    if (m->valid_flags & MEAS_VALID_I_C) {
        pos += snprintf(out + pos, out_len - pos, ",\"i_c\":%.2f", m->i_c);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"i_c\":null");
    }
    
    // Công suất tác dụng - luôn thêm vào JSON, null nếu không đọc được
    if (m->valid_flags & MEAS_VALID_P_TOT) {
        pos += snprintf(out + pos, out_len - pos, ",\"p_tot\":%.3f", m->p_tot);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"p_tot\":null");
    }
    if (m->valid_flags & MEAS_VALID_P_A) {
        pos += snprintf(out + pos, out_len - pos, ",\"p_a\":%.3f", m->p_a);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"p_a\":null");
    }
    if (m->valid_flags & MEAS_VALID_P_B) {
        pos += snprintf(out + pos, out_len - pos, ",\"p_b\":%.3f", m->p_b);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"p_b\":null");
    }
    if (m->valid_flags & MEAS_VALID_P_C) {
        pos += snprintf(out + pos, out_len - pos, ",\"p_c\":%.3f", m->p_c);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"p_c\":null");
    }
    
    // Công suất phản kháng - luôn thêm vào JSON, null nếu không đọc được
    if (m->valid_flags & MEAS_VALID_Q_TOT) {
        pos += snprintf(out + pos, out_len - pos, ",\"q_tot\":%.3f", m->q_tot);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"q_tot\":null");
    }
    if (m->valid_flags & MEAS_VALID_Q_A) {
        pos += snprintf(out + pos, out_len - pos, ",\"q_a\":%.3f", m->q_a);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"q_a\":null");
    }
    if (m->valid_flags & MEAS_VALID_Q_B) {
        pos += snprintf(out + pos, out_len - pos, ",\"q_b\":%.3f", m->q_b);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"q_b\":null");
    }
    if (m->valid_flags & MEAS_VALID_Q_C) {
        pos += snprintf(out + pos, out_len - pos, ",\"q_c\":%.3f", m->q_c);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"q_c\":null");
    }
    
    // Hệ số công suất - luôn thêm vào JSON, null nếu không đọc được
    if (m->valid_flags & MEAS_VALID_PF_A) {
        pos += snprintf(out + pos, out_len - pos, ",\"pf_a\":%.3f", m->pf_a);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"pf_a\":null");
    }
    if (m->valid_flags & MEAS_VALID_PF_B) {
        pos += snprintf(out + pos, out_len - pos, ",\"pf_b\":%.3f", m->pf_b);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"pf_b\":null");
    }
    if (m->valid_flags & MEAS_VALID_PF_C) {
        pos += snprintf(out + pos, out_len - pos, ",\"pf_c\":%.3f", m->pf_c);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"pf_c\":null");
    }
    
    // Tần số - luôn thêm vào JSON, null nếu không đọc được
    if (m->valid_flags & MEAS_VALID_FREQ) {
        pos += snprintf(out + pos, out_len - pos, ",\"freq\":%.2f", m->freq);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"freq\":null");
    }
    
    // Năng lượng - luôn thêm vào JSON, null nếu không đọc được
    if (m->valid_flags & MEAS_VALID_E_ACTIVE) {
        pos += snprintf(out + pos, out_len - pos, ",\"e_active\":%.3f", m->e_active_total);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"e_active\":null");
    }
    if (m->valid_flags & MEAS_VALID_E_REACTIVE) {
        pos += snprintf(out + pos, out_len - pos, ",\"e_reactive\":%.3f", m->e_reactive_total);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"e_reactive\":null");
    }
    
    // Nhiệt độ - luôn thêm vào JSON, null nếu không đọc được
    if (m->valid_flags & MEAS_VALID_TEMP) {
        pos += snprintf(out + pos, out_len - pos, ",\"temp\":%.2f", m->temperature);
    } else {
        pos += snprintf(out + pos, out_len - pos, ",\"temp\":null");
    }
    
    pos += snprintf(out + pos, out_len - pos, "}");
}

// Hàm build JSON kết hợp dữ liệu Modbus và Vibration
void build_combined_json(const measurement_t *modbus_data, const vibration_data_t *vib_data, char *out, int out_len)
{
    if (!out || out_len == 0) {
        return;
    }

    int pos = 0;
    
    // Timestamp - ưu tiên từ modbus, nếu không có thì dùng vibration, nếu không có thì dùng thời gian hiện tại
    uint64_t ts_ms = 0;
    if (modbus_data && modbus_data->ts_ms > 0) {
        ts_ms = modbus_data->ts_ms;
    } else if (vib_data && vib_data->valid && vib_data->ts_ms > 0) {
        ts_ms = vib_data->ts_ms;
    } else {
        ts_ms = time_utils_get_timestamp_ms();
    }
    
    pos += snprintf(out + pos, out_len - pos, "{\"ts\":%llu", (unsigned long long)ts_ms);
    
    // Kiểm tra time sync
    bool time_synced = time_utils_is_synchronized();
    if (!time_synced && ts_ms == 0) {
        pos += snprintf(out + pos, out_len - pos, ",\"time_sync\":false");
    } else if (!time_synced && ts_ms > 0) {
        pos += snprintf(out + pos, out_len - pos, ",\"time_sync\":false,\"time_estimated\":true");
    }
    
    // Thêm datetime string nếu timestamp hợp lệ
    if (ts_ms > 0) {
        time_t timestamp = (time_t)(ts_ms / 1000);
        char datetime_str[32];
        if (time_utils_format_datetime(timestamp, datetime_str, sizeof(datetime_str)) == ESP_OK) {
            pos += snprintf(out + pos, out_len - pos, ",\"datetime\":\"%s\"", datetime_str);
        }
    }
    
    // === DỮ LIỆU MODBUS ===
    if (modbus_data) {
        // Điện áp 3 pha
        if (modbus_data->valid_flags & MEAS_VALID_U_A) {
            pos += snprintf(out + pos, out_len - pos, ",\"u_a\":%.2f", modbus_data->u_a);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"u_a\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_U_B) {
            pos += snprintf(out + pos, out_len - pos, ",\"u_b\":%.2f", modbus_data->u_b);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"u_b\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_U_C) {
            pos += snprintf(out + pos, out_len - pos, ",\"u_c\":%.2f", modbus_data->u_c);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"u_c\":null");
        }
        
        // Dòng điện 3 pha
        if (modbus_data->valid_flags & MEAS_VALID_I_A) {
            pos += snprintf(out + pos, out_len - pos, ",\"i_a\":%.2f", modbus_data->i_a);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"i_a\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_I_B) {
            pos += snprintf(out + pos, out_len - pos, ",\"i_b\":%.2f", modbus_data->i_b);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"i_b\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_I_C) {
            pos += snprintf(out + pos, out_len - pos, ",\"i_c\":%.2f", modbus_data->i_c);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"i_c\":null");
        }
        
        // Công suất tác dụng
        if (modbus_data->valid_flags & MEAS_VALID_P_TOT) {
            pos += snprintf(out + pos, out_len - pos, ",\"p_tot\":%.3f", modbus_data->p_tot);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"p_tot\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_P_A) {
            pos += snprintf(out + pos, out_len - pos, ",\"p_a\":%.3f", modbus_data->p_a);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"p_a\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_P_B) {
            pos += snprintf(out + pos, out_len - pos, ",\"p_b\":%.3f", modbus_data->p_b);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"p_b\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_P_C) {
            pos += snprintf(out + pos, out_len - pos, ",\"p_c\":%.3f", modbus_data->p_c);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"p_c\":null");
        }
        
        // Công suất phản kháng
        if (modbus_data->valid_flags & MEAS_VALID_Q_TOT) {
            pos += snprintf(out + pos, out_len - pos, ",\"q_tot\":%.3f", modbus_data->q_tot);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"q_tot\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_Q_A) {
            pos += snprintf(out + pos, out_len - pos, ",\"q_a\":%.3f", modbus_data->q_a);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"q_a\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_Q_B) {
            pos += snprintf(out + pos, out_len - pos, ",\"q_b\":%.3f", modbus_data->q_b);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"q_b\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_Q_C) {
            pos += snprintf(out + pos, out_len - pos, ",\"q_c\":%.3f", modbus_data->q_c);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"q_c\":null");
        }
        
        // Hệ số công suất
        if (modbus_data->valid_flags & MEAS_VALID_PF_A) {
            pos += snprintf(out + pos, out_len - pos, ",\"pf_a\":%.3f", modbus_data->pf_a);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"pf_a\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_PF_B) {
            pos += snprintf(out + pos, out_len - pos, ",\"pf_b\":%.3f", modbus_data->pf_b);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"pf_b\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_PF_C) {
            pos += snprintf(out + pos, out_len - pos, ",\"pf_c\":%.3f", modbus_data->pf_c);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"pf_c\":null");
        }
        
        // Tần số
        if (modbus_data->valid_flags & MEAS_VALID_FREQ) {
            pos += snprintf(out + pos, out_len - pos, ",\"freq\":%.2f", modbus_data->freq);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"freq\":null");
        }
        
        // Năng lượng
        if (modbus_data->valid_flags & MEAS_VALID_E_ACTIVE) {
            pos += snprintf(out + pos, out_len - pos, ",\"e_active\":%.3f", modbus_data->e_active_total);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"e_active\":null");
        }
        if (modbus_data->valid_flags & MEAS_VALID_E_REACTIVE) {
            pos += snprintf(out + pos, out_len - pos, ",\"e_reactive\":%.3f", modbus_data->e_reactive_total);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"e_reactive\":null");
        }
        
        // Nhiệt độ
        if (modbus_data->valid_flags & MEAS_VALID_TEMP) {
            pos += snprintf(out + pos, out_len - pos, ",\"temp\":%.2f", modbus_data->temperature);
        } else {
            pos += snprintf(out + pos, out_len - pos, ",\"temp\":null");
        }
    } else {
        // Không có dữ liệu modbus -> tất cả null
        pos += snprintf(out + pos, out_len - pos, 
            ",\"u_a\":null,\"u_b\":null,\"u_c\":null"
            ",\"i_a\":null,\"i_b\":null,\"i_c\":null"
            ",\"p_tot\":null,\"p_a\":null,\"p_b\":null,\"p_c\":null"
            ",\"q_tot\":null,\"q_a\":null,\"q_b\":null,\"q_c\":null"
            ",\"pf_a\":null,\"pf_b\":null,\"pf_c\":null"
            ",\"freq\":null"
            ",\"e_active\":null,\"e_reactive\":null"
            ",\"temp\":null");
    }
    
    // === DỮ LIỆU VIBRATION TỪ ESP32 NODE ===
    if (vib_data && vib_data->valid) {
        pos += snprintf(out + pos, out_len - pos, 
            ",\"vibration\":{"
            "\"node_id\":\"%.*s\","
            "\"motor_id\":\"%.*s\","
            "\"fs\":%.1f,"
            "\"n_samples\":%u,"
            "\"ax_rms\":%.6f,"
            "\"ay_rms\":%.6f,"
            "\"az_rms\":%.6f,"
            "\"vib_rms\":%.6f,"
            "\"vib_peak\":%.6f,"
            "\"crest_factor\":%.3f,"
            "\"kurtosis\":%.3f"
            "}",
            15, vib_data->node_id,
            15, vib_data->motor_id,
            vib_data->fs_hz,
            (unsigned)vib_data->n_samples,
            vib_data->ax_rms,
            vib_data->ay_rms,
            vib_data->az_rms,
            vib_data->vib_rms,
            vib_data->vib_peak,
            vib_data->crest_factor,
            vib_data->kurtosis);
    } else {
        // Không có dữ liệu vibration -> null
        pos += snprintf(out + pos, out_len - pos, 
            ",\"vibration\":null");
    }
    
    pos += snprintf(out + pos, out_len - pos, "}");
    
    // Đảm bảo null-terminated
    if (pos >= out_len) {
        out[out_len - 1] = '\0';
    }
}