# Project Documentation

## 1. Project Overview
Dự án này là firmware ESP-IDF cho ESP32, hoạt động như một nút đo lường Modbus master để thu thập dữ liệu điện năng và nhiệt độ từ các slave công nghiệp. Ứng dụng quản lý kết nối WiFi, đồng bộ thời gian qua SNTP, dựng payload JSON từ dữ liệu đo, và cung cấp lớp tích hợp để đẩy dữ liệu sang hệ thống bên ngoài như API backend, database và web dashboard.

Hệ thống được tổ chức theo mô hình xử lý thời gian thực với FreeRTOS, sử dụng mutex để bảo vệ trạng thái dùng chung và tách riêng các component cho Modbus, JSON và thời gian. Thiết kế hiện tại tối ưu cho một thiết bị nhúng đơn nhiệm vụ nhưng vẫn đủ rõ ràng để mở rộng sang pipeline giám sát dữ liệu ở tầng hệ thống.

## 2. System Architecture Diagram
```mermaid
flowchart LR
	subgraph HW["Hardware Layer"]
		M1["Modbus Slave 1\nPower Meter"]
		M2["Modbus Slave 2\nTemperature Controller"]
		SW["Modbus Enable Switch GPIO"]
		LEDW["WiFi LED GPIO"]
		LEDM["Modbus Reading LED GPIO"]
		ESP["ESP32 Node\nmain.c + FreeRTOS"]
	end

	subgraph FW["Firmware Layer"]
		MB["mb_master\nModbus RTU Master"]
		JU["json_utils\nBuild measurement JSON"]
		TU["time_utils\nSNTP + Timestamp"]
		WIFI["WiFi STA + Reconnect Task"]
		STATE["Mutex-protected State\nWiFi state + cached measurement"]
	end

	subgraph EXT["External Integration Layer"]
		API["API Backend\n(ngoài workspace)"]
		DB["Database\n(ngoài workspace)"]
		WEB["Web Frontend\n(ngoài workspace)"]
	end

	M1 -->|RS485 / Modbus RTU| MB
	M2 -->|RS485 / Modbus RTU| MB
	SW -->|GPIO input| ESP
	ESP --> LEDW
	ESP --> LEDM

	ESP --> MB
	ESP --> TU
	ESP --> WIFI
	ESP <--> STATE

	MB --> JU
	TU --> JU
	JU -->|JSON payload| WIFI
	WIFI -->|HTTP / MQTT / TCP tùy lớp tích hợp| API
	API --> DB
	WEB -->|REST / WebSocket / polling| API
	WEB -->|render dashboard| USER["User"]
	API -. dữ liệu lịch sử .-> WEB
	DB -. lưu trữ đo lường .-> API
```

## 3. Technology Stack
| Lớp | Công nghệ | Vai trò |
|---|---|---|
| Ngôn ngữ firmware | C | Ngôn ngữ chính của toàn bộ ứng dụng nhúng |
| Framework | ESP-IDF v5.5.1 | Build system, driver, WiFi, event loop, timer, networking |
| RTOS | FreeRTOS | Task scheduling, mutex, delay, đồng bộ luồng |
| MCU target | ESP32 | Thiết bị chạy firmware |
| Giao thức công nghiệp | Modbus RTU Master | Đọc dữ liệu từ các slave qua `esp-modbus` |
| Mạng | WiFi STA | Kết nối mạng và tự reconnect |
| Networking stack | lwIP, esp_netif | Nền tảng TCP/IP cho WiFi và thời gian mạng |
| Thời gian | SNTP / time_utils | Lấy timestamp và định dạng datetime |
| Dữ liệu | JSON / json_utils | Dựng payload từ measurement data |
| I/O | driver/gpio | Điều khiển LED và đọc công tắc enable Modbus |
| Cấu hình | NVS Flash | Lưu cấu hình và trạng thái runtime của hệ thống |
| Build | CMake + Ninja | Cấu hình và biên dịch project ESP-IDF |
| Tích hợp ngoài repo | API Backend, Database, Web Frontend | Hệ thống tiêu thụ và hiển thị dữ liệu |

## 4. Directory Structure
```text
tempt_power/
├── CMakeLists.txt              # Root CMake entry cho ESP-IDF
├── sdkconfig                   # Cấu hình build đã sinh từ menuconfig
├── dependencies.lock           # Khóa phiên bản component phụ thuộc
├── project.md                  # Tài liệu dự án này
├── main/                       # Entry point của firmware
│   ├── main.c                  # WiFi, Modbus, task, GPIO, luồng dữ liệu
│   ├── CMakeLists.txt          # Khai báo component main
│   └── Kconfig.projbuild       # Cấu hình GPIO/WiFi qua menuconfig
├── components/                 # Custom components của project
│   ├── mb_master/              # Modbus master đọc dữ liệu đo
│   ├── json_utils/             # Build JSON từ measurement/vibration structures
│   └── time_utils/             # SNTP, timestamp, format thời gian
├── build/                      # Artefacts sinh ra từ quá trình build
├── .vscode/                    # Cấu hình VS Code
├── .devcontainer/              # Môi trường container phát triển
└── .clangd                     # Cấu hình language server
```

## 5. Core Data Flow
```mermaid
sequenceDiagram
	autonumber
	participant SW as GPIO Switch
	participant APP as ESP32 Firmware
	participant MB as mb_master
	participant TIME as time_utils
	participant JSON as json_utils
	participant NET as WiFi / Network Layer
	participant API as API Backend
	participant DB as Database
	participant WEB as Web Frontend
	participant USER as User

	SW->>APP: Bật / tắt chu kỳ đọc Modbus
	APP->>MB: mb_master_read_measurement()
	MB-->>APP: measurement_t
	APP->>TIME: time_utils_get_timestamp_ms()
	TIME-->>APP: ts_ms
	APP->>JSON: build_combined_json(modbus_data, vib_data, out, len)
	JSON-->>APP: JSON payload

	APP->>NET: Gửi payload qua lớp mạng
	NET->>API: POST / publish dữ liệu
	API->>DB: Lưu dữ liệu đo và trạng thái
	WEB->>API: Request dữ liệu hoặc subscribe update
	API-->>WEB: Trả dữ liệu tổng hợp
	WEB-->>USER: Hiển thị dashboard và biểu đồ
```

## 6. Local Setup & Execution
1. Mở terminal ESP-IDF trên Windows để nạp đầy đủ biến môi trường.
2. Chuyển vào thư mục project:
```powershell
cd D:\iot\esp32\nodes\tempt_power
```
3. Chọn target ESP32 nếu cần cấu hình lại:
```powershell
idf.py set-target esp32
```
4. Mở menu cấu hình để kiểm tra WiFi, GPIO, và các tùy chọn Modbus:
```powershell
idf.py menuconfig
```
5. Biên dịch project:
```powershell
idf.py build
```
6. Nạp firmware và mở monitor serial, thay `COMx` bằng cổng thực tế:
```powershell
idf.py -p COMx flash monitor
```
7. Nếu cần clean build sau thay đổi lớn:
```powershell
idf.py fullclean
idf.py build
```

## Notes
- Repository hiện tại chỉ chứa firmware ESP32 và các custom components nội bộ.
- Các thành phần backend, database và web frontend được mô tả ở mức kiến trúc tích hợp, không có source code trong workspace này.
