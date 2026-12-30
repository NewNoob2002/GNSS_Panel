// 业务接口到页面的完整链路：panel_link 存储、PanelAdapter、HAL 与真实页面；与 PanelLoop 相同的调用顺序，单线程运行。
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "App.h"
#include "HAL_Manager.h"
#include "I18n.h"
#include "PanelAdapter.h"
#include "PanelStore.h"
#include "UI/Common/RequestFeedback.h"
#include "hal_device_checks.h"

namespace {

using i18n::TextId;

constexpr int kWidth = 294, kHeight = 126;
uint16_t g_pixels[kWidth * 20];
App* g_app = nullptr;
panel::PanelAdapter g_adapter;

void
advance(unsigned ms) {
    for (unsigned i = 0; i < ms; i += 10) {
        lv_tick_inc(10);
        g_adapter.update(lv_tick_get());
        g_app->update();
        lv_timer_handler();
    }
}

lv_obj_t*
find_text(lv_obj_t* root, const char* text) {
    if (lv_obj_is_hidden(root)) {
        return nullptr;
    }
    if (lv_obj_check_type(root, &lv_label_class) && std::strcmp(lv_label_get_text(root), text) == 0) {
        return root;
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
        if (auto* found = find_text(lv_obj_get_child(root, static_cast<int32_t>(i)), text)) {
            return found;
        }
    }
    return nullptr;
}

bool
shown(const char* text) {
    return find_text(lv_screen_active(), text) != nullptr;
}

bool
shown(TextId id) {
    return shown(i18n::text(id));
}

bool
on_page(const char* name) {
    return std::strcmp(g_app->current_page(), name) == 0;
}

void
focus(TextId id) {
    for (int i = 0; i < 10 && !find_text(g_app->focused(), i18n::text(id)); ++i) {
        g_app->on_input(App::InputAction::NextFocus);
        advance(50);
    }
    assert(find_text(g_app->focused(), i18n::text(id)));
}

template <class State>
State
read(const char* name) {
    State state{};
    assert(hal::read(hal::manager().getDevice(name), state) == DeviceObject::RES_OK);
    return state;
}

template <class Command>
int
write(const char* name, const Command& command) {
    return hal::write(hal::manager().getDevice(name), command);
}

panel_request_t
requests() {
    panel_request_t value;
    panel_get_request(&value);
    return value;
}

void
set_phase(panel_power_phase_t phase, panel_power_cause_t cause = PANEL_CAUSE_USER) {
    const panel_power_t power{static_cast<uint8_t>(phase), static_cast<uint8_t>(cause)};
    panel_set_power(&power);
}

/** 业务上报之前不得出现演示值。 */
void
test_no_demo_data() {
    assert(!read<hal::BatteryState>(hal::names::Battery).valid);
    const auto gnss = read<hal::GNSSState>(hal::names::GNSS);
    assert(!gnss.position_valid && !gnss.satellites_valid && gnss.latitude == 0);
    assert(!read<hal::WorkState>(hal::names::Work).valid);
    assert(!read<hal::RecorderState>(hal::names::Recorder).valid);
    assert(!read<hal::WifiState>(hal::names::WiFi).valid);
    assert(!read<hal::ClockState>(hal::names::Clock).time_valid);
    const auto board = read<hal::BoardState>(hal::names::Board);
    assert(!board.capabilities.simulated && board.firmware[0] == '\0');
    assert(on_page("Pages/Startup") && !shown("DEMO"));
}

void
report_all() {
    panel_battery_t battery{};
    battery.valid = true;
    battery.percent = 200; // 越界值钳位
    battery.voltage = NAN;
    battery.charge = 2;
    panel_set_battery(&battery);
    panel_gnss_t gnss{};
    gnss.valid = true;
    gnss.fix = 5;
    gnss.satellites_used = 20;
    gnss.satellites_tracked = 30;
    gnss.constellations_valid = true;
    gnss.gps = 1, gnss.bds = 2, gnss.glonass = 3, gnss.galileo = 4, gnss.sbas = 5, gnss.qzss = 6, gnss.irnss = 7;
    gnss.latitude = 31.5;
    gnss.longitude = 121.25;
    gnss.altitude = 8;
    panel_set_gnss(&gnss);
    const panel_work_t work{true, {0, 1, 9, 3, 0}};
    panel_set_work(&work);
    panel_ntrip_t ntrip{};
    ntrip.client_on = true;
    const uint8_t client_ip[] = {10, 0, 0, 2}, server_ip[] = {10, 0, 0, 1};
    std::memcpy(ntrip.client_ip, client_ip, 4);
    std::memcpy(ntrip.server_ip, server_ip, 4);
    std::strcpy(ntrip.client_mountpoint, "RTCM32");
    std::strcpy(ntrip.server_mountpoint, "BASE01");
    panel_set_ntrip(&ntrip);
    panel_record_t record{};
    record.valid = true;
    record.cfg = {0, 1, 0x04};
    record.space_mb = 512;
    std::strcpy(record.name, "R001");
    panel_set_record(&record);
    panel_wifi_t wifi{};
    wifi.valid = wifi.switchable = true;
    std::strcpy(wifi.ssid, "123456789012345汉字"); // 第 16 字节落在汉字中间
    panel_set_wifi(&wifi);
    const panel_clock_t clock{true, 23, 59, 58};
    panel_set_clock(&clock);
    panel_device_t device{};
    device.valid = true;
    std::memcpy(device.firmware, "0123456789ABCDEF", 16); // 没有 NUL
    panel_set_device(&device);
    g_adapter.update(lv_tick_get());
}

void
test_reported_values() {
    report_all();
    const auto battery = read<hal::BatteryState>(hal::names::Battery);
    assert(battery.valid && battery.level_percent == 100 && battery.voltage == 0
           && battery.charge == hal::ChargeState::Fast && !battery.temperature_valid);
    auto gnss = read<hal::GNSSState>(hal::names::GNSS);
    assert(gnss.position_valid && gnss.fix == hal::FixStatus::Float && gnss.latitude == 31.5);
    assert((gnss.constellations == std::array<unsigned, 7>{1, 2, 3, 4, 5, 6, 7}));
    const auto work = read<hal::WorkState>(hal::names::Work);
    assert(work.valid && !work.pending && !work.rejected && work.protocol == 4 && work.channel == 3);
    assert(work.ntrip == hal::NtripRole::Client && work.ntrip_ip[3] == 2
           && std::strcmp(work.ntrip_mountpoint.data(), "RTCM32") == 0);
    const auto record = read<hal::RecorderState>(hal::names::Recorder);
    assert(record.valid && record.type == 0 && record.interval == 4 && !record.recording);
    assert(std::strcmp(read<hal::WifiState>(hal::names::WiFi).ssid.data(), "123456789012345") == 0);
    const auto clock = read<hal::ClockState>(hal::names::Clock);
    assert(clock.time_valid && clock.hour == 23 && clock.source == hal::ClockSource::Host);
    assert(std::strcmp(read<hal::BoardState>(hal::names::Board).firmware.data(), "0123456789ABCDE") == 0);

    // 非法坐标与失效的定位都不能留下旧位置。
    panel_gnss_t bad{};
    bad.valid = true;
    bad.fix = 4;
    bad.latitude = NAN;
    panel_set_gnss(&bad);
    g_adapter.update(lv_tick_get());
    gnss = read<hal::GNSSState>(hal::names::GNSS);
    assert(!gnss.position_valid && gnss.satellites_valid && gnss.latitude == 0);
    report_all();
}

/** 请求、确认、拒绝、过期回复与超时。 */
void
test_requests() {
    const uint32_t first = requests().seq[PANEL_REQ_WORK];
    assert(write(hal::names::Work, hal::WorkCommand{hal::WorkTarget::Base, 2, 7}) == DeviceObject::RES_OK);
    auto request = requests();
    assert(request.seq[PANEL_REQ_WORK] == first + 1);
    assert(request.work.base == 1 && request.work.radio_on == 1 && request.work.radio_protocol == 4
           && request.work.radio_channel == 7 && request.work.ntrip_server == 0);
    // 提交后立即显示请求值；待确认期间业务照常周期上报旧值，也不会冲掉。
    report_all();
    auto work = read<hal::WorkState>(hal::names::Work);
    assert(work.pending && work.mode == hal::WorkMode::Base && work.channel == 7);

    panel_ack(PANEL_REQ_WORK, first, 0); // 过期或从未发出的序号
    panel_ack(PANEL_REQ_WORK, 0, 0);
    panel_ack(static_cast<panel_req_t>(99), 1, 0);
    g_adapter.update(lv_tick_get());
    assert(read<hal::WorkState>(hal::names::Work).pending);

    const panel_work_t applied{true, request.work};
    panel_set_work(&applied);
    panel_ack(PANEL_REQ_WORK, request.seq[PANEL_REQ_WORK], 0);
    g_adapter.update(lv_tick_get());
    work = read<hal::WorkState>(hal::names::Work);
    assert(!work.pending && !work.rejected && work.mode == hal::WorkMode::Base && work.channel == 7);

    // 网络基站：关闭电台，协议与信道保持原值，显示 Server 侧信息。拒绝后恢复为业务值。
    assert(write(hal::names::Work, hal::WorkCommand{hal::WorkTarget::Ntrip, 0, 0}) == DeviceObject::RES_OK);
    request = requests();
    assert(request.work.ntrip_server == 1 && request.work.radio_on == 0 && request.work.radio_protocol == 4
           && request.work.radio_channel == 7);
    work = read<hal::WorkState>(hal::names::Work);
    assert(work.ntrip == hal::NtripRole::Server && std::strcmp(work.ntrip_mountpoint.data(), "BASE01") == 0);
    panel_ack(PANEL_REQ_WORK, request.seq[PANEL_REQ_WORK], -5);
    g_adapter.update(lv_tick_get());
    work = read<hal::WorkState>(hal::names::Work);
    assert(!work.pending && work.rejected && work.radio_on && work.ntrip == hal::NtripRole::Client);

    // 录制：停止时保留设置；连续两次操作后，对第一次的回复无效。
    assert(write(hal::names::Recorder, hal::RecorderCommand{hal::RecordAction::Start, 1, 5}) == DeviceObject::RES_OK);
    const auto start = requests();
    assert(start.record.on == 1 && start.record.type == 2 && start.record.interval == 0x18);
    assert(write(hal::names::Recorder, hal::RecorderCommand{hal::RecordAction::Stop, 0, 0}) == DeviceObject::RES_OK);
    const auto stop = requests();
    assert(stop.record.on == 0 && stop.record.type == 2 && stop.record.interval == 0x18);
    panel_ack(PANEL_REQ_RECORD, start.seq[PANEL_REQ_RECORD], 0);
    g_adapter.update(lv_tick_get());
    assert(read<hal::RecorderState>(hal::names::Recorder).pending);
    panel_ack(PANEL_REQ_RECORD, stop.seq[PANEL_REQ_RECORD], 0);
    g_adapter.update(lv_tick_get());
    assert(!read<hal::RecorderState>(hal::names::Recorder).pending);

    // Wi-Fi：业务始终不回复，到时限后解除待确认，之后可以再次操作；迟到的成功回复仍有效。
    assert(write(hal::names::WiFi, hal::WifiCommand{true}) == DeviceObject::RES_OK);
    const auto wifi = requests();
    assert(wifi.wifi_on == 1);
    advance(panel::PanelAdapter::kRequestTimeoutMs - 200);
    assert(read<hal::WifiState>(hal::names::WiFi).pending);
    advance(400);
    assert(!read<hal::WifiState>(hal::names::WiFi).pending);
}

/** 开机由业务决定；自检等待业务首次上报。 */
void
test_power_on() {
    auto* power = hal::manager().getDevice(hal::names::Power);
    assert(on_page("Pages/Startup"));
    const uint32_t before = requests().seq[PANEL_REQ_POWER];
    (void)hal::ioctl(power, hal::kRequestPowerOn);
    (void)hal::ioctl(power, hal::kRequestPowerOn); // 待回复期间不重复请求
    const auto request = requests();
    assert(request.seq[PANEL_REQ_POWER] == before + 1 && request.power == PANEL_ACTION_ON);
    advance(1000);
    assert(on_page("Pages/Startup") && !read<hal::PowerState>(hal::names::Power).powered_on);
    set_phase(PANEL_POWER_ON);
    panel_ack(PANEL_REQ_POWER, request.seq[PANEL_REQ_POWER], 0);
    advance(500);
    assert(on_page("Pages/SystemLoading"));
    advance(15000);
    assert(on_page("Pages/Dialplate"));
    for (const auto& result : hal_test::snapshot<dp::Init>().results) {
        assert(result.status == DataProc::InitializationStatus::Ok);
    }
}

/** 页面区分“已接收”与“被拒绝”，并显示 NTRIP 信息。 */
void
test_page_feedback() {
    assert(g_app->show_page("Pages/SystemInfos"));
    advance(800);
    assert(shown("10.0.0.2") && shown("RTCM32"));
    assert(g_app->back());
    advance(800);

    page::RequestFeedback feedback;
    feedback.begin();
    feedback.poll(false, true);
    assert(feedback.text == TextId::RequestRejected);
    feedback.begin();
    feedback.poll(false, false);
    assert(feedback.text == TextId::RequestReceived);
    feedback.begin();
    lv_tick_inc(page::RequestFeedback::kTimeoutMs);
    feedback.poll(true, false);
    feedback.poll(false, true); // 页面已提示超时，适配层随后解除待确认
    assert(feedback.text == TextId::RequestTimeout);
}

panel_request_t
hold_power_action(TextId action) {
    assert(g_app->show_page("Pages/SystemDash"));
    advance(600);
    focus(TextId::PowerTitle);
    g_app->on_input(App::InputAction::Confirm);
    advance(200);
    focus(action);
    const uint32_t before = requests().seq[PANEL_REQ_POWER];
    g_app->on_input(App::InputAction::Press);
    advance(2600);
    g_app->on_input(App::InputAction::Release);
    assert(on_page("Pages/SaveConfig"));
    advance(9500); // 8 s 倒计时，可取消；结束后才提交
    const auto request = requests();
    assert(request.seq[PANEL_REQ_POWER] == before + 1);
    return request;
}

void
test_power_off() {
    // 业务拒绝：提示后返回首页，可以再次操作。重启与关机相同。
    for (const auto action : {TextId::ShutdownAction, TextId::RebootAction}) {
        const auto refused = hold_power_action(action);
        assert(refused.power == (action == TextId::RebootAction ? PANEL_ACTION_REBOOT : PANEL_ACTION_OFF));
        advance(1000);
        assert(on_page("Pages/SaveConfig") && !shown(TextId::RequestRejected)); // 等待业务回复
        panel_ack(PANEL_REQ_POWER, refused.seq[PANEL_REQ_POWER], 1);
        advance(500);
        assert(on_page("Pages/SaveConfig") && shown(TextId::RequestRejected));
        advance(3000);
        assert(on_page("Pages/Dialplate"));
    }

    const auto accepted = hold_power_action(TextId::ShutdownAction);
    assert(!shown(TextId::RequestRejected)); // 上一次的拒绝不残留
    set_phase(PANEL_POWER_SHUTTING);
    panel_ack(PANEL_REQ_POWER, accepted.seq[PANEL_REQ_POWER], 0);
    advance(3000);
    assert(on_page("Pages/SaveConfig") && shown(TextId::SaveConfigPowerOffPushKey));
    set_phase(PANEL_POWER_OFF);
    advance(1000);
    assert(on_page("Pages/Startup"));

    // 业务主动关机。
    set_phase(PANEL_POWER_ON);
    advance(16000);
    assert(on_page("Pages/Dialplate"));
    set_phase(PANEL_POWER_SHUTTING, PANEL_CAUSE_LOW_BATTERY);
    advance(1000);
    assert(on_page("Pages/SaveConfig") && shown(TextId::SaveConfigPowerOffLowBattery));
    set_phase(PANEL_POWER_OFF);
    advance(1000);
    assert(on_page("Pages/Startup"));
}

} // namespace

int
main() {
    lv_init();
    lv_display_t* display = lv_display_create(kWidth, kHeight);
    lv_display_set_buffers(display, g_pixels, nullptr, sizeof(g_pixels), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*) { lv_display_flush_ready(d); });
    g_adapter.begin(lv_tick_get());
    {
        App app;
        g_app = &app;
        assert(app.init());
        advance(500);
        test_no_demo_data();
        test_reported_values();
        test_requests();
        report_all();
        test_power_on();
        test_page_feedback();
        test_power_off();
    }
    g_adapter.end();
    lv_display_delete(display);
    std::puts("panel_adapter: OK");
    return 0;
}
