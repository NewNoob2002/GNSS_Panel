#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include "DataProc.h"
#include "Def/DP_Battery.h"
#include "Def/DP_Work.h"
#include "DemoModel.h"
#include "DemoStatus.h"
#include "HAL_Def.h"
#include "HAL_Manager.h"
#include "PanelService.h"
#include "lvgl.h"

namespace {

DeviceObject*
device(const char* name) {
    auto* dev = hal::manager().getDevice(name);
    assert(dev != nullptr);
    return dev;
}

template <class State>
State
read_state(const char* name) {
    State value{};
    assert(hal::read(device(name), value) == DeviceObject::RES_OK);
    return value;
}

template <size_t N>
std::array<char, N>
make_text(const char* text) {
    std::array<char, N> buf{};
    std::snprintf(buf.data(), buf.size(), "%s", text);
    return buf;
}

struct HandlerSpy {
    int power_on_calls = 0;
    int power_on_result = DeviceObject::RES_OK;

    int power_calls = 0;
    hal::PowerCommand last_power = hal::PowerCommand::Off;
    int power_result = DeviceObject::RES_OK;

    int work_calls = 0;
    hal::WorkCommand last_work{};
    int work_result = DeviceObject::RES_OK;
    bool work_sync_publish = false;
    hal::WorkState work_sync_state{};

    int recorder_calls = 0;
    hal::RecorderCommand last_recorder{};
    int recorder_result = DeviceObject::RES_OK;
    bool recorder_sync_publish = false;
    hal::RecorderState recorder_sync_state{};

    int wifi_calls = 0;
    hal::WifiCommand last_wifi{};
    int wifi_result = DeviceObject::RES_OK;
    bool wifi_sync_publish = false;
    hal::WifiState wifi_sync_state{};

    int brightness_calls = 0;
    uint8_t last_brightness = 0;
    int brightness_result = DeviceObject::RES_OK;

    int init_info_calls = 0;
    int init_poll_calls = 0;
};

int
on_power_on(void* ctx) {
    auto* spy = static_cast<HandlerSpy*>(ctx);
    ++spy->power_on_calls;
    return spy->power_on_result;
}

int
on_power(void* ctx, hal::PowerCommand action) {
    auto* spy = static_cast<HandlerSpy*>(ctx);
    ++spy->power_calls;
    spy->last_power = action;
    return spy->power_result;
}

int
on_work(void* ctx, const hal::WorkCommand& command) {
    auto* spy = static_cast<HandlerSpy*>(ctx);
    ++spy->work_calls;
    spy->last_work = command;
    if (spy->work_sync_publish) {
        assert(panel::publish(spy->work_sync_state));
    }
    return spy->work_result;
}

int
on_recorder(void* ctx, const hal::RecorderCommand& command) {
    auto* spy = static_cast<HandlerSpy*>(ctx);
    ++spy->recorder_calls;
    spy->last_recorder = command;
    if (spy->recorder_sync_publish) {
        assert(panel::publish(spy->recorder_sync_state));
    }
    return spy->recorder_result;
}

int
on_wifi(void* ctx, const hal::WifiCommand& command) {
    auto* spy = static_cast<HandlerSpy*>(ctx);
    ++spy->wifi_calls;
    spy->last_wifi = command;
    if (spy->wifi_sync_publish) {
        assert(panel::publish(spy->wifi_sync_state));
    }
    return spy->wifi_result;
}

int
on_brightness(void* ctx, uint8_t percent) {
    auto* spy = static_cast<HandlerSpy*>(ctx);
    ++spy->brightness_calls;
    spy->last_brightness = percent;
    return spy->brightness_result;
}

void
on_init_info(void* ctx, hal::InitInfo& info) {
    auto* spy = static_cast<HandlerSpy*>(ctx);
    ++spy->init_info_calls;
    info.name = "biz-step";
    info.stage = hal::InitStage::HostLink;
}

void
on_init_poll(void* ctx, hal::InitPoll& poll) {
    auto* spy = static_cast<HandlerSpy*>(ctx);
    ++spy->init_poll_calls;
    poll.status = hal::InitStatus::Ok;
    std::snprintf(poll.detail.data(), poll.detail.size(), "step=%u elapsed=%u", poll.step, poll.elapsed_ms);
}

void
test_publish_and_isolation() {
    panel::reset();
    DemoStatus::sample(0);

    // 仅发布 Battery 时，Battery 走业务数据，其余领域仍保留演示行为。
    hal::BatteryState bat{};
    bat.valid = true;
    bat.level_percent = 63;
    bat.gauge_percent = 62.5f;
    bat.voltage = 7.85f;
    bat.temperature_valid = true;
    bat.temperature = 31.2f;
    bat.charge = hal::ChargeState::Fast;
    bat.external_power = true;
    bat.current_ma = 1450;
    bat.current_valid = true;
    assert(panel::publish(bat));

    DemoStatus::sample(30000);
    assert(read_state<hal::BatteryState>(hal::names::Battery) == bat);
    assert(read_state<hal::ClockState>(hal::names::Clock).uptime_ms == 30000);

    // 链路中断由业务发布 valid=false 表达，不回退到演示值。
    hal::BatteryState lost{};
    lost.valid = false;
    assert(panel::publish(lost));
    assert(read_state<hal::BatteryState>(hal::names::Battery) == lost);

    // 其余领域逐个发布并验证读取一致。
    hal::PowerState power{true, false, false, hal::PowerCause::Host};
    assert(panel::publish(power));
    assert(read_state<hal::PowerState>(hal::names::Power) == power);

    hal::GNSSState gnss{};
    gnss.position_valid = true;
    gnss.latitude = 22.5431;
    gnss.longitude = 114.0579;
    gnss.altitude = 45.2;
    gnss.satellites_valid = true;
    gnss.satellites_used = 18;
    gnss.satellites_tracked = 26;
    gnss.constellations_valid = true;
    gnss.constellations = {6, 8, 2, 2, 0, 0, 0};
    gnss.fix = hal::FixStatus::Fixed;
    assert(panel::publish(gnss));
    assert(read_state<hal::GNSSState>(hal::names::GNSS) == gnss);

    hal::ClockState clk{true, 23, 59, 58, hal::ClockSource::Host, 123456};
    assert(panel::publish(clk));
    assert(read_state<hal::ClockState>(hal::names::Clock) == clk);

    hal::WorkState work{};
    work.valid = true;
    work.mode = hal::WorkMode::Base;
    work.radio_on = true;
    work.protocol = 3;
    work.channel = 5;
    work.ntrip = hal::NtripRole::None;
    assert(panel::publish(work));
    assert(read_state<hal::WorkState>(hal::names::Work) == work);

    hal::RecorderState rec{};
    rec.valid = true;
    rec.recording = true;
    rec.reported_recording = true;
    rec.type = 1;
    rec.interval = 4;
    rec.name = make_text<17>("BIZ-001");
    rec.space_mb = 512.25f;
    assert(panel::publish(rec));
    assert(read_state<hal::RecorderState>(hal::names::Recorder) == rec);

    hal::WifiState wifi{};
    wifi.valid = true;
    wifi.available = true;
    wifi.on = true;
    wifi.station = false;
    wifi.ssid = make_text<17>("GNSS-AP");
    wifi.ip = {10, 0, 0, 1};
    assert(panel::publish(wifi));
    assert(read_state<hal::WifiState>(hal::names::WiFi) == wifi);

    // Board 发布时忽略 brightness，读取结果始终使用本地亮度。
    assert(hal::write(device(hal::names::Board), hal::BrightnessCommand{80}) == DeviceObject::RES_OK);
    hal::BoardState board{};
    board.firmware = make_text<16>("2.3.4");
    board.hardware = make_text<16>("RK3506-B");
    board.build = make_text<24>("2026-12-23");
    board.uptime_s = 777;
    board.capabilities = {false, true, true, true, true, 3000};
    board.brightness = 20;
    assert(panel::publish(board));

    const auto read_board = read_state<hal::BoardState>(hal::names::Board);
    assert(read_board.firmware == board.firmware);
    assert(read_board.hardware == board.hardware);
    assert(read_board.build == board.build);
    assert(read_board.uptime_s == 777);
    assert(read_board.capabilities == board.capabilities);
    assert(read_board.brightness == 80);

    // 恢复本地默认亮度。
    assert(hal::write(device(hal::names::Board), hal::BrightnessCommand{100}) == DeviceObject::RES_OK);
}

void
test_publish_validation() {
    panel::reset();
    const float nan_f = std::numeric_limits<float>::quiet_NaN();
    const float inf_f = std::numeric_limits<float>::infinity();
    const double nan_d = std::numeric_limits<double>::quiet_NaN();
    const double inf_d = std::numeric_limits<double>::infinity();

    // Power
    hal::PowerState good_power{true, false, false, hal::PowerCause::LowBattery};
    assert(panel::publish(good_power));
    hal::PowerState bad_power = good_power;
    bad_power.cause = static_cast<hal::PowerCause>(99);
    assert(!panel::publish(bad_power));
    assert(read_state<hal::PowerState>(hal::names::Power) == good_power);

    // Battery
    hal::BatteryState good_bat{true, 50, 50.0f, 7.6f, true, 25.0f, hal::ChargeState::Normal, true, 500, true};
    assert(panel::publish(good_bat));
    {
        auto bad = good_bat;
        bad.level_percent = 101;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_bat;
        bad.gauge_percent = -0.1f;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_bat;
        bad.gauge_percent = 100.1f;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_bat;
        bad.gauge_percent = nan_f;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_bat;
        bad.voltage = inf_f;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_bat;
        bad.temperature = -inf_f;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_bat;
        bad.charge = static_cast<hal::ChargeState>(99);
        assert(!panel::publish(bad));
    }
    assert(read_state<hal::BatteryState>(hal::names::Battery) == good_bat);

    // GNSS
    hal::GNSSState good_gnss{};
    good_gnss.position_valid = true;
    good_gnss.latitude = 30.0;
    good_gnss.longitude = 120.0;
    good_gnss.altitude = 10.0;
    good_gnss.fix = hal::FixStatus::Float;
    assert(panel::publish(good_gnss));
    {
        auto bad = good_gnss;
        bad.latitude = nan_d;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_gnss;
        bad.longitude = inf_d;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_gnss;
        bad.altitude = -inf_d;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_gnss;
        bad.latitude = 90.1;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_gnss;
        bad.latitude = -90.1;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_gnss;
        bad.longitude = 180.1;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_gnss;
        bad.longitude = -180.1;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_gnss;
        bad.fix = static_cast<hal::FixStatus>(99);
        assert(!panel::publish(bad));
    }
    assert(read_state<hal::GNSSState>(hal::names::GNSS) == good_gnss);
    // position_valid=false 时不限制经纬度范围，但仍要求有限。
    {
        auto ok_invalid_pos = good_gnss;
        ok_invalid_pos.position_valid = false;
        ok_invalid_pos.latitude = 999.0;
        ok_invalid_pos.longitude = -999.0;
        assert(panel::publish(ok_invalid_pos));
        assert(read_state<hal::GNSSState>(hal::names::GNSS) == ok_invalid_pos);
    }

    // Clock
    hal::ClockState good_clk{true, 8, 30, 45, hal::ClockSource::Host, 100};
    assert(panel::publish(good_clk));
    {
        auto bad = good_clk;
        bad.hour = 24;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_clk;
        bad.minute = 60;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_clk;
        bad.second = 60;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_clk;
        bad.source = static_cast<hal::ClockSource>(99);
        assert(!panel::publish(bad));
    }
    assert(read_state<hal::ClockState>(hal::names::Clock) == good_clk);

    // Work
    hal::WorkState good_work{true, false, hal::WorkMode::Rover, true, 1, 2, hal::NtripRole::None};
    assert(panel::publish(good_work));
    {
        auto bad = good_work;
        bad.protocol = hal::kRadioProtocolCount;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_work;
        bad.channel = hal::kRadioChannelCount;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_work;
        bad.mode = static_cast<hal::WorkMode>(99);
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_work;
        bad.ntrip = static_cast<hal::NtripRole>(99);
        assert(!panel::publish(bad));
    }
    assert(read_state<hal::WorkState>(hal::names::Work) == good_work);

    // Recorder
    hal::RecorderState good_rec{true, false, false, 0, 2, make_text<17>("OK"), 100.0f, false};
    assert(panel::publish(good_rec));
    {
        auto bad = good_rec;
        bad.type = hal::kRecordTypeCount;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_rec;
        bad.interval = hal::kRecordIntervalCount;
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_rec;
        bad.name.fill('X');
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_rec;
        bad.space_mb = nan_f;
        assert(!panel::publish(bad));
    }
    assert(read_state<hal::RecorderState>(hal::names::Recorder) == good_rec);

    // WiFi
    hal::WifiState good_wifi{true, true, false, false, true, make_text<17>("NET"), {192, 168, 1, 10}};
    assert(panel::publish(good_wifi));
    {
        auto bad = good_wifi;
        bad.ssid.fill('W');
        assert(!panel::publish(bad));
    }
    assert(read_state<hal::WifiState>(hal::names::WiFi) == good_wifi);

    // Board
    hal::BoardState good_board{};
    good_board.firmware = make_text<16>("1.1.0");
    good_board.hardware = make_text<16>("HW1");
    good_board.build = make_text<24>("B1");
    good_board.brightness = 7; // 非法亮度在 publish 时被忽略。
    assert(panel::publish(good_board));
    {
        auto bad = good_board;
        bad.firmware.fill('F');
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_board;
        bad.hardware.fill('H');
        assert(!panel::publish(bad));
    }
    {
        auto bad = good_board;
        bad.build.fill('B');
        assert(!panel::publish(bad));
    }
    assert(read_state<hal::BoardState>(hal::names::Board).firmware == good_board.firmware);
}

void
test_commands_pending_and_sync_publish() {
    panel::reset();
    demo::model().power = {false, false, false, hal::PowerCause::User};
    demo::model().work = {true, false, hal::WorkMode::Rover, true, 0, 1, hal::NtripRole::None};
    demo::model().recorder = {true, false, false, 0, 1, make_text<17>("DEMO"), 100.0f, false};

    // 已发布但未注册处理函数：返回失败，绝不修改演示模型。
    assert(panel::publish(hal::PowerState{true, false, false, hal::PowerCause::User}));
    assert(panel::publish(hal::WorkState{true, false, hal::WorkMode::Rover, true, 1, 2, hal::NtripRole::None}));
    assert(panel::publish(hal::RecorderState{true, false, false, 0, 1, make_text<17>("REC"), 200.0f, false}));
    assert(panel::publish(hal::WifiState{true, true, false, false, false, make_text<17>("AP"), {10, 0, 0, 1}}));

    assert(hal::ioctl(device(hal::names::Power), hal::kRequestPowerOn) == DeviceObject::RES_UNKNOWN);
    assert(hal::write(device(hal::names::Power), hal::PowerCommand::Off) == DeviceObject::RES_UNKNOWN);
    assert(!demo::model().power.powered_on && !demo::model().power.standby);

    assert(hal::write(device(hal::names::Work), hal::WorkCommand{hal::WorkTarget::Base, 2, 3})
           == DeviceObject::RES_UNSUPPORT);
    assert(demo::model().work.mode == hal::WorkMode::Rover && demo::model().work.channel == 1);

    assert(hal::write(device(hal::names::Recorder), hal::RecorderCommand{hal::RecordAction::Start, 1, 2})
           == DeviceObject::RES_UNSUPPORT);
    assert(!demo::model().recorder.recording);

    assert(hal::write(device(hal::names::WiFi), hal::WifiCommand{true}) == DeviceObject::RES_UNSUPPORT);

    // 注册处理函数，检验非法命令不触发回调。
    HandlerSpy spy{};
    panel::Handlers handlers{};
    handlers.context = &spy;
    handlers.power_on = on_power_on;
    handlers.power = on_power;
    handlers.work = on_work;
    handlers.recorder = on_recorder;
    handlers.wifi = on_wifi;
    panel::set_brightness_output(on_brightness, &spy);
    handlers.init_info = on_init_info;
    handlers.init_poll = on_init_poll;
    assert(panel::set_handlers(handlers));

    assert(hal::write(device(hal::names::Power), static_cast<hal::PowerCommand>(99)) == DeviceObject::RES_PARAM_ERROR);
    assert(spy.power_calls == 0);

    assert(hal::write(device(hal::names::Work), hal::WorkCommand{hal::WorkTarget::Rover, 0, 0})
           == DeviceObject::RES_PARAM_ERROR);
    assert(hal::write(device(hal::names::Work), hal::WorkCommand{hal::WorkTarget::Rover, hal::kRadioProtocolCount, 1})
           == DeviceObject::RES_PARAM_ERROR);
    assert(hal::write(device(hal::names::Work), hal::WorkCommand{static_cast<hal::WorkTarget>(99), 0, 1})
           == DeviceObject::RES_PARAM_ERROR);
    assert(spy.work_calls == 0);

    assert(hal::write(device(hal::names::Recorder), hal::RecorderCommand{static_cast<hal::RecordAction>(99), 0, 0})
           == DeviceObject::RES_PARAM_ERROR);
    assert(hal::write(device(hal::names::Recorder),
                      hal::RecorderCommand{hal::RecordAction::Start, hal::kRecordTypeCount, 0})
           == DeviceObject::RES_PARAM_ERROR);
    assert(hal::write(device(hal::names::Recorder),
                      hal::RecorderCommand{hal::RecordAction::Start, 0, hal::kRecordIntervalCount})
           == DeviceObject::RES_PARAM_ERROR);
    assert(spy.recorder_calls == 0);

    assert(hal::write(device(hal::names::Board), hal::BrightnessCommand{50}) == DeviceObject::RES_PARAM_ERROR);
    assert(spy.brightness_calls == 0);

    // Power 处理函数路由：成功与失败。
    spy.power_on_result = DeviceObject::RES_OK;
    assert(hal::ioctl(device(hal::names::Power), hal::kRequestPowerOn) == DeviceObject::RES_OK);
    assert(spy.power_on_calls == 1);
    spy.power_on_result = DeviceObject::RES_UNSUPPORT;
    assert(hal::ioctl(device(hal::names::Power), hal::kRequestPowerOn) == DeviceObject::RES_UNKNOWN);
    assert(spy.power_on_calls == 2);

    spy.power_result = DeviceObject::RES_OK;
    assert(hal::write(device(hal::names::Power), hal::PowerCommand::Reboot) == DeviceObject::RES_OK);
    assert(spy.power_calls == 1 && spy.last_power == hal::PowerCommand::Reboot);
    spy.power_result = DeviceObject::RES_INIT_FAILED;
    assert(hal::write(device(hal::names::Power), hal::PowerCommand::Off) == DeviceObject::RES_UNKNOWN);
    assert(spy.power_calls == 2 && spy.last_power == hal::PowerCommand::Off);

    // Work：失败原样返回且不置 pending；成功置 pending=true；下一次 publish 清除 pending。
    spy.work_result = DeviceObject::RES_INIT_FAILED;
    assert(hal::write(device(hal::names::Work), hal::WorkCommand{hal::WorkTarget::Base, 2, 4})
           == DeviceObject::RES_INIT_FAILED);
    assert(spy.work_calls == 1 && !read_state<hal::WorkState>(hal::names::Work).pending);

    spy.work_result = DeviceObject::RES_OK;
    assert(hal::write(device(hal::names::Work), hal::WorkCommand{hal::WorkTarget::Base, 2, 4}) == DeviceObject::RES_OK);
    assert(read_state<hal::WorkState>(hal::names::Work).pending);

    hal::WorkState confirmed_work{true, false, hal::WorkMode::Base, true, 2, 4, hal::NtripRole::None};
    assert(panel::publish(confirmed_work));
    assert(!read_state<hal::WorkState>(hal::names::Work).pending);

    // Work：回调内同步 publish(pending=false)，返回 RES_OK 后不得再置回 pending=true。
    spy.work_sync_publish = true;
    spy.work_sync_state = {true, false, hal::WorkMode::Rover, true, 3, 6, hal::NtripRole::None};
    assert(hal::write(device(hal::names::Work), hal::WorkCommand{hal::WorkTarget::Rover, 3, 6})
           == DeviceObject::RES_OK);
    const auto synced_work = read_state<hal::WorkState>(hal::names::Work);
    assert(!synced_work.pending && synced_work.protocol == 3 && synced_work.channel == 6);
    spy.work_sync_publish = false;

    // Recorder：pending 置位、publish 清除、回调内同步 publish 不置回。
    spy.recorder_result = DeviceObject::RES_UNSUPPORT;
    assert(hal::write(device(hal::names::Recorder), hal::RecorderCommand{hal::RecordAction::Start, 1, 3})
           == DeviceObject::RES_UNSUPPORT);
    assert(!read_state<hal::RecorderState>(hal::names::Recorder).pending);

    spy.recorder_result = DeviceObject::RES_OK;
    assert(hal::write(device(hal::names::Recorder), hal::RecorderCommand{hal::RecordAction::Start, 1, 3})
           == DeviceObject::RES_OK);
    assert(read_state<hal::RecorderState>(hal::names::Recorder).pending);
    assert(panel::publish(hal::RecorderState{true, true, false, 1, 3, make_text<17>("REC2"), 190.0f, true}));
    assert(!read_state<hal::RecorderState>(hal::names::Recorder).pending);

    spy.recorder_sync_publish = true;
    spy.recorder_sync_state = {true, false, false, 1, 3, make_text<17>("REC2"), 190.0f, false};
    assert(hal::write(device(hal::names::Recorder), hal::RecorderCommand{hal::RecordAction::Stop, 0, 0})
           == DeviceObject::RES_OK);
    assert(!read_state<hal::RecorderState>(hal::names::Recorder).pending);
    spy.recorder_sync_publish = false;

    // WiFi：pending 置位、publish 清除、回调内同步 publish 不置回。
    spy.wifi_result = DeviceObject::RES_UNKNOWN;
    assert(hal::write(device(hal::names::WiFi), hal::WifiCommand{true}) == DeviceObject::RES_UNKNOWN);
    assert(!read_state<hal::WifiState>(hal::names::WiFi).pending);

    spy.wifi_result = DeviceObject::RES_OK;
    assert(hal::write(device(hal::names::WiFi), hal::WifiCommand{true}) == DeviceObject::RES_OK);
    assert(spy.last_wifi.on && read_state<hal::WifiState>(hal::names::WiFi).pending);
    assert(panel::publish(hal::WifiState{true, true, true, false, false, make_text<17>("AP"), {10, 0, 0, 1}}));
    assert(!read_state<hal::WifiState>(hal::names::WiFi).pending);

    spy.wifi_sync_publish = true;
    spy.wifi_sync_state = {true, true, false, false, false, make_text<17>("AP"), {10, 0, 0, 1}};
    assert(hal::write(device(hal::names::WiFi), hal::WifiCommand{false}) == DeviceObject::RES_OK);
    assert(!read_state<hal::WifiState>(hal::names::WiFi).pending && !read_state<hal::WifiState>(hal::names::WiFi).on);
    spy.wifi_sync_publish = false;

    // Brightness：处理函数失败时不更新亮度；成功时更新。
    assert(read_state<hal::BoardState>(hal::names::Board).brightness == 100);
    spy.brightness_result = DeviceObject::RES_UNSUPPORT;
    assert(hal::write(device(hal::names::Board), hal::BrightnessCommand{40}) == DeviceObject::RES_UNSUPPORT);
    assert(spy.brightness_calls == 1 && spy.last_brightness == 40);
    assert(read_state<hal::BoardState>(hal::names::Board).brightness == 100);

    spy.brightness_result = DeviceObject::RES_OK;
    assert(hal::write(device(hal::names::Board), hal::BrightnessCommand{60}) == DeviceObject::RES_OK);
    assert(spy.brightness_calls == 2 && spy.last_brightness == 60);
    assert(read_state<hal::BoardState>(hal::names::Board).brightness == 60);

    // 业务重新登记处理函数不影响本机亮度输出。
    assert(panel::set_handlers(handlers));
    assert(hal::write(device(hal::names::Board), hal::BrightnessCommand{80}) == DeviceObject::RES_OK);
    assert(spy.brightness_calls == 3 && spy.last_brightness == 80);

    // Init 回调路由与不成对校验。
    hal::InitInfo info{};
    info.step = 2;
    assert(hal::ioctl(device(hal::names::Init), hal::kInitializationInfo, info) == DeviceObject::RES_OK);
    assert(spy.init_info_calls == 1 && std::strcmp(info.name, "biz-step") == 0
           && info.stage == hal::InitStage::HostLink);

    hal::InitPoll poll{};
    poll.step = 2;
    poll.elapsed_ms = 350;
    assert(hal::ioctl(device(hal::names::Init), hal::kPollInitialization, poll) == DeviceObject::RES_OK);
    assert(spy.init_poll_calls == 1 && poll.status == hal::InitStatus::Ok
           && std::strcmp(poll.detail.data(), "step=2 elapsed=350") == 0);

    // init 两项不成对时返回 false 且原有处理函数保持生效。
    panel::Handlers bad_handlers{};
    bad_handlers.init_info = on_init_info;
    assert(!panel::set_handlers(bad_handlers));
    bad_handlers = {};
    bad_handlers.init_poll = on_init_poll;
    assert(!panel::set_handlers(bad_handlers));

    info = {};
    info.step = 1;
    assert(hal::ioctl(device(hal::names::Init), hal::kInitializationInfo, info) == DeviceObject::RES_OK);
    assert(spy.init_info_calls == 2 && std::strcmp(info.name, "biz-step") == 0);

    // reset 后清除业务数据与处理函数，恢复演示行为。
    panel::reset();
    // 亮度输出归本机，reset 后仍有效；取消登记后只记录。
    assert(hal::write(device(hal::names::Board), hal::BrightnessCommand{60}) == DeviceObject::RES_OK);
    assert(spy.brightness_calls == 4);
    panel::set_brightness_output(nullptr, nullptr);
    assert(hal::write(device(hal::names::Board), hal::BrightnessCommand{100}) == DeviceObject::RES_OK);
    assert(spy.brightness_calls == 4 && read_state<hal::BoardState>(hal::names::Board).brightness == 100);
    assert(read_state<hal::GNSSState>(hal::names::GNSS).fix == hal::FixStatus::Single);
    assert(hal::write(device(hal::names::Work), hal::WorkCommand{hal::WorkTarget::Ntrip, 0, 0})
           == DeviceObject::RES_OK);
    assert(read_state<hal::WorkState>(hal::names::Work).ntrip == hal::NtripRole::Server);

    info = {};
    info.step = 0;
    assert(hal::ioctl(device(hal::names::Init), hal::kInitializationInfo, info) == DeviceObject::RES_OK);
    assert(std::strcmp(info.name, "configuration") == 0 && info.stage == hal::InitStage::Configuration);
}

void
test_dataproc_end_to_end() {
    panel::reset();
    assert(DataProc_Init(lv_tick_get));
    auto* main_node = DataProc::Broker()->mainNode();
    assert(main_node != nullptr);

    hal::BatteryState bat{};
    bat.valid = true;
    bat.level_percent = 42;
    bat.gauge_percent = 41.5f;
    bat.voltage = 7.55f;
    bat.temperature_valid = true;
    bat.temperature = 29.0f;
    bat.charge = hal::ChargeState::Normal;
    bat.external_power = true;
    bat.current_ma = 900;
    bat.current_valid = true;
    assert(panel::publish(bat));

    hal::WorkState work{true, false, hal::WorkMode::Rover, true, 1, 2, hal::NtripRole::None};
    assert(panel::publish(work));

    // 推进 lv tick 覆盖 Battery(200ms) 与 Work(500ms) 轮询周期。
    lv_tick_inc(600);
    DataProc_RunLoop();

    hal::BatteryState dp_bat{};
    assert(dp::Battery::pull(*main_node, dp_bat) == DataNode::RES_OK);
    assert(dp_bat == bat);

    hal::WorkState dp_work{};
    assert(dp::Work::pull(*main_node, dp_work) == DataNode::RES_OK);
    assert(dp_work == work);

    // 经 Work 节点发出命令到达业务处理函数，并立即反映 pending=true。
    HandlerSpy spy{};
    panel::Handlers handlers{};
    handlers.context = &spy;
    handlers.work = on_work;
    assert(panel::set_handlers(handlers));

    const hal::WorkCommand cmd{hal::WorkTarget::Base, 4, 7};
    assert(dp::Work::notify(*main_node, cmd) == DataNode::RES_OK);
    assert(spy.work_calls == 1 && spy.last_work.target == hal::WorkTarget::Base && spy.last_work.protocol == 4
           && spy.last_work.channel == 7);

    assert(dp::Work::pull(*main_node, dp_work) == DataNode::RES_OK);
    assert(dp_work.pending);

    // 业务发布确认态后推进 tick，节点拿到最新值且 pending 清除。
    hal::WorkState confirmed{true, false, hal::WorkMode::Base, true, 4, 7, hal::NtripRole::None};
    assert(panel::publish(confirmed));
    lv_tick_inc(600);
    DataProc_RunLoop();
    assert(dp::Work::pull(*main_node, dp_work) == DataNode::RES_OK);
    assert(dp_work == confirmed);

    assert(DataProc_Deinit());
    panel::reset();
}

} // namespace

int
main() {
    lv_init();
    test_publish_and_isolation();
    test_publish_validation();
    test_commands_pending_and_sync_publish();
    test_dataproc_end_to_end();
    lv_deinit();
    return 0;
}
