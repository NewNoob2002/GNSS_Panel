#include "Backend.h"

#include <cstdio>
#include <cstring>

#include "App.h"
#include "AppPlatform.h"
#include "HAL/HAL.h"
#include "Log.h"
#include "SystemState.h"
#include "mcu_version_config.h"

namespace {
constexpr bool
same_text(const char* a, const char* b) {
    return *a == *b && (*a == '\0' || same_text(a + 1, b + 1));
}

// mcu_config.h 找不到生成的版本头时会回退到 V0.0.0；模拟器必须显示产品真实版本。
static_assert(!same_text(SOFTWARE_VERSION, "V0.0.0"), "模拟器未取到生成的 mcu_version_config.h");

bool cold_boot_wait = true; // 冷启动等待开机确认

// 主板版本：V1.5 带 MP2762A，V1.3 没有（GPIO 控制充电）；与 HAL::I2C_Scan 的推断一致。
void
set_board(bool v15) {
    BoardInfo_t& board = State::Board();
    board.online_device.mp2762 = v15;
    std::snprintf(board.hardware_version, sizeof(board.hardware_version), "%s", v15 ? "V1.5" : "V1.3");
}

// 模拟主控上报的数据（冷启动时已在线；驻留后开机时固件清除主控数据，见 simulate_host）。
void
report_host_data() {
    HostReport_t& host = State::Host();
    host.online = true;
    auto& position = host.position;
    position.coordinate_status = position_fix;
    position.satellite_number_used = 18;
    position.satellite_number_track = 26;
    position.coordinate_lat = 31.230416;
    position.coordinate_lon = 121.473701;
    position.coordinate_alt = 12.5;
    host.work = {rover_mode, On_Off_Status_ON,  radio_mode_rx,    1,
                 3,          On_Off_Status_OFF, On_Off_Status_OFF}; // TRIMTALK，信道 3
    auto& record = host.record;
    record.record_type = 1;
    record.record_interval = 0x00;
    record.record_leftspace = 2048.0f;
    std::memcpy(record.record_name, "SIM0001", 7);
    auto& wifi = host.wifi;
    wifi.wifi_status = On_Off_Status_ON;
    std::snprintf(wifi.wifi_ssid, sizeof(wifi.wifi_ssid), "%s-SIM", PRODUCT_NAME);
    wifi.wifi_ip[0] = 192;
    wifi.wifi_ip[1] = 168;
    wifi.wifi_ip[2] = 10;
    wifi.wifi_ip[3] = 1;
    auto& stars = host.starMap;
    stars.numberGPS = 8;
    stars.numberBDS = 14;
    stars.numberGLONASS = 6;
    stars.numberGALILEO = 4;
    stars.numberSBAS = 2;
    stars.numberQZSS = 3;
    stars.numberIRNSS = 1;
}

// 模拟器中的初始状态：板卡与电池（代替 HAL）和主控已上报的数据（代替面板协议）。
void
init_system_info() {
    State::Reset();
    BoardInfo_t& board = State::Board();
    std::snprintf(board.software_version, sizeof(board.software_version), "%s", SOFTWARE_VERSION);
    set_board(true);
    board.online_device.bq40z50 = true;
    auto& battery = State::Power().batteryInfo;
    battery.sample_valid = true;
    battery.Percent = 76;
    battery.Voltage_f = 7.92f;
    battery.Temp_f = 32.0f;
    battery.Percent_f = 76.0f;
    battery.chargeStatus = notCharge;
    battery.current_ma = -350;
    battery.current_valid = true;
    State::Power().ExternalPower = 1;
    report_host_data();
}

void
print_controls() {
    std::puts("Controls: arrows/wheel = focus, Enter/middle click = press/release (hold 2s on Startup),\n"
              "          Esc/right click = back, Ctrl+Enter = commit, left click = pointer, Q = quit.\n"
              "HC32 events: H = host shutdown request, L = low-battery shutdown, F = forced shutdown,\n"
              "             T/G = battery temperature +5/-5 C, C = toggle charging, B/N = battery -10/+10%,\n"
              "             V = toggle board V1.5/V1.3 (MP2762A present or not; checked at the next power-on).");
}

// 模拟主控：读走面板请求即确认（代替协议的完整读出），1 s 后应用 Wi-Fi；读到关机标志即确认关机
// （固件电源时序随后 8 s 断电进入驻留）；每秒刷新一次星图数据。
void
simulate_host(uint32_t now) {
    static uint32_t wifi_since = 0;
    static bool wifi_applying = false; // 已收到设定，1 s 后应用
    static uint32_t last_stars = 0;
    static uint32_t offline_since = 0;
    // 驻留后开机：主控重新上电启动，约 3 s 后重新上报数据。
    if (!systemInfo.host.online) {
        if (offline_since == 0) {
            offline_since = now;
        } else if (systemInfo.power.panel_power_on && now - offline_since >= 3000) {
            offline_since = 0;
            report_host_data();
            APP_LOG_I("Sim", "host: online again");
        }
    }
    const PanelRequest_t& request = systemInfo.request;
    HostReport_t& host = State::Host();
    if (request.wifi_pending) {
        State::Confirm_Wifi(State::Wifi_Revision());
        wifi_since = now;
        wifi_applying = true;
        APP_LOG_I("Sim", "host: wifi set %s", request.wifi_on ? "on" : "off");
    }
    if (wifi_applying && now - wifi_since >= 1000) {
        wifi_applying = false;
        host.wifi.wifi_status = request.wifi_on;
    }
    if (request.work_pending) {
        State::Confirm_Work(State::Work_Revision());
        const WorkConfig_t& work = host.work;
        APP_LOG_I("Sim", "host: work mode %d, radio %s, protocol %u, channel %u, ntrip server %d", work.work_mode,
                  work.radio_status ? "on" : "off", work.radio_protocol, work.radio_channel, work.NtripServer_status);
    }
    if (request.record_op || request.record_settings_pending) {
        State::Confirm_Record(State::Record_Revision(), true);
        const RecordInfo_t& record = host.record;
        APP_LOG_I("Sim", "host: record %s, type %u, interval 0x%02x", record.record_status ? "start" : "stop",
                  record.record_type, record.record_interval);
    }
    if (systemInfo.power.poweroff_flag) {
        State::Host_ShutdownAcknowledged();
        APP_LOG_I("Sim", "host: shutdown acknowledged");
    }
    if (now - last_stars >= 1000) {
        last_stars = now;
        ++host.starMap.sequence;
    }
}
} // namespace

namespace backend {
const char* const kWindowTitle = "HC32 " PRODUCT_NAME " simulator";

bool
parse_args(int argc, char** argv) {
    if (argc != 1) {
        std::fprintf(stderr, "Usage: %s (note: --random-status is only supported with SIM_BACKEND=Demo)\n", argv[0]);
        return false;
    }
    return true;
}

App*
start() {
    init_system_info();
    HAL::HAL_Init();
    App_Init();
    print_controls();
    return App_Get();
}

uint32_t
update() {
    HAL::HAL_Update();
    simulate_host(lv_tick_get());
    App_Update();
    const uint32_t next = lv_timer_handler();
    if (cold_boot_wait && systemInfo.power.panel_power_on) {
        // SDL 事件循环维持冷启动界面；Startup 确认后再退出固件等待并拉高主控电源。
        HAL::Power_OnCheck();
        cold_boot_wait = false;
    }
    return next;
}

void
stop() {
    App_Deinit(); // 页面与 DataNode 在 LVGL 对象仍有效时清理
}

// 原始电平仅模拟按键，开机由 Startup 完整长按请求。
void
set_power_key(bool pressed) {
    HAL::Sim_SetPowerKey(pressed);
}

// 模拟 HAL/主控事件，便于检查平台驱动的流程。
void
on_key(SDL_Keycode key) {
    // 模拟器代替 HAL 与主控写入电源域。
    auto& power = State::Power();
    auto& battery = power.batteryInfo;
    switch (key) {
        case SDLK_h: State::Host_ShutdownRequested(); break;
        case SDLK_l: power.LowBatteryPowerOff = true; break;
        case SDLK_f: State::Request_ForcedShutdown(); break;
        case SDLK_t: battery.Temp_f += 5.0f; break;
        case SDLK_g: battery.Temp_f -= 5.0f; break;
        case SDLK_c:
            battery.chargeStatus = battery.chargeStatus == notCharge ? normalCharge : notCharge;
            battery.current_ma = battery.chargeStatus == notCharge ? -350 : 1600;
            break;
        case SDLK_b: battery.Percent = battery.Percent >= 10 ? battery.Percent - 10 : 0; break;
        case SDLK_n: battery.Percent = battery.Percent <= 90 ? battery.Percent + 10 : 100; break;
        case SDLK_v:
            set_board(!systemInfo.board.online_device.mp2762);
            APP_LOG_I("Sim", "board %s", systemInfo.board.hardware_version);
            return;
        default: return;
    }
    battery.Percent_f = battery.Percent; // SystemInfos 显示浮点电量
    APP_LOG_I("Sim", "temperature %.1f C, battery %u%%, charging %d, shutdown flags host=%d low=%d forced=%d",
              static_cast<double>(battery.Temp_f), battery.Percent, battery.chargeStatus != notCharge,
              power.LinuxPowerOff, power.LowBatteryPowerOff, power.Force_ShutDown);
}
} // namespace backend
