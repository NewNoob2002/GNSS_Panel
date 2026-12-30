#include "PanelAdapter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "Log.h"
#include "PanelStore.h"

namespace panel {
namespace {

constexpr uint32_t kRefreshMs = 200;

// 页面选项下标 -> 业务编码，与 HC32 BusinessDevice 的表一致。
constexpr uint8_t kRadioProtocolCode[] = {1, 2, 4, 5, 9, 10, 13, 16};
constexpr uint8_t kRecordTypeCode[] = {0x01, 0x02};
constexpr uint8_t kRecordIntervalCode[] = {0xff, 0x00, 0x01, 0x02, 0x04, 0x18};
static_assert(sizeof(kRadioProtocolCode) == hal::kRadioProtocolCount);
static_assert(sizeof(kRecordTypeCode) == hal::kRecordTypeCount);
static_assert(sizeof(kRecordIntervalCode) == hal::kRecordIntervalCount);

/** 未知编码按第 0 项显示。 */
template <size_t N>
unsigned
code_index(const uint8_t (&table)[N], uint8_t code) {
    const auto* found = std::find(table, table + N, code);
    return found == table + N ? 0U : static_cast<unsigned>(found - table);
}

/** 来源不要求以 NUL 结尾；截断时不留下半个 UTF-8 字符。 */
template <size_t N, size_t M>
void
copy_text(std::array<char, N>& dst, const char (&src)[M]) {
    size_t length = strnlen(src, M);
    if (length > N - 1) {
        length = N - 1;
        while (length > 0 && (static_cast<unsigned char>(src[length]) & 0xC0U) == 0x80U) {
            --length;
        }
    }
    dst = {};
    std::memcpy(dst.data(), src, length);
}

float
finite_or_zero(float value) {
    return std::isfinite(value) ? value : 0.0f;
}

} // namespace

void
PanelAdapter::begin(uint64_t now_ms) {
    now_ms_ = now_ms;
    was_on_ = false;
    Handlers handlers;
    handlers.context = this;
    handlers.power_on = on_power_on;
    handlers.power = on_power;
    handlers.work = on_work;
    handlers.recorder = on_recorder;
    handlers.wifi = on_wifi;
    handlers.init_info = on_init_info;
    handlers.init_poll = on_init_poll;
    (void)set_handlers(handlers); // init_info/init_poll 成对，不会失败
    sync();
}

void
PanelAdapter::update(uint64_t now_ms) {
    now_ms_ = now_ms;
    if (store::version() != version_ || now_ms - synced_ms_ >= kRefreshMs) {
        sync();
    }
}

void
PanelAdapter::end() {
    reset();
}

PanelAdapter::Reply
PanelAdapter::reply(panel_req_t which) const {
    const uint32_t seq = info_.request.seq[which];
    if (seq == 0U) {
        return Reply::None;
    }
    if (info_.ack[which].seq == seq) {
        return info_.ack[which].result == 0 ? Reply::Accepted : Reply::Rejected;
    }
    return now_ms_ - waits_[which].since_ms >= kRequestTimeoutMs ? Reply::Rejected : Reply::Pending;
}

void
PanelAdapter::sync() {
    version_ = store::snapshot(info_);
    synced_ms_ = now_ms_;
    for (size_t i = 0; i < waits_.size(); ++i) {
        if (waits_[i].seq != info_.request.seq[i]) {
            waits_[i] = {info_.request.seq[i], now_ms_};
        }
    }
    publish_power();
    publish_battery();
    publish_gnss();
    publish_work();
    publish_record();
    publish_wifi();
    publish_device();
}

void
PanelAdapter::publish_power() {
    hal::PowerState state;
    state.powered_on = info_.power.phase == PANEL_POWER_ON || info_.power.phase == PANEL_POWER_SHUTTING;
    state.shutting_down = info_.power.phase == PANEL_POWER_SHUTTING;
    was_on_ = was_on_ || state.powered_on;
    // 启动后的首次待机本来就在开机页；只有运行过再关机才需要通知页面返回。
    state.standby = !state.powered_on && was_on_;
    switch (info_.power.cause) {
        case PANEL_CAUSE_HOST: state.cause = hal::PowerCause::Host; break;
        case PANEL_CAUSE_LOW_BATTERY: state.cause = hal::PowerCause::LowBattery; break;
        case PANEL_CAUSE_FORCED: state.cause = hal::PowerCause::Forced; break;
        default: break;
    }
    state.request_pending = reply(PANEL_REQ_POWER) == Reply::Pending;
    state.request_rejected = reply(PANEL_REQ_POWER) == Reply::Rejected;
    (void)publish(state);
}

void
PanelAdapter::publish_battery() {
    const panel_battery_t& in = info_.battery;
    hal::BatteryState state;
    state.valid = in.valid;
    state.level_percent = std::min<unsigned>(in.percent, 100U);
    state.gauge_percent = static_cast<float>(state.level_percent);
    state.voltage = finite_or_zero(in.voltage);
    state.temperature_valid = in.valid && in.temperature_valid && std::isfinite(in.temperature);
    state.temperature = finite_or_zero(in.temperature);
    state.charge = in.charge == 1U   ? hal::ChargeState::Normal
                   : in.charge == 2U ? hal::ChargeState::Fast
                                     : hal::ChargeState::NotCharging;
    state.external_power = in.external_power;
    state.current_ma = in.current_ma;
    state.current_valid = in.valid && in.current_valid;
    (void)publish(state);
}

void
PanelAdapter::publish_gnss() {
    const panel_gnss_t& in = info_.gnss;
    hal::GNSSState state;
    if (in.valid) {
        state.fix = in.fix == 1U   ? hal::FixStatus::Single
                    : in.fix == 4U ? hal::FixStatus::Fixed
                    : in.fix == 5U ? hal::FixStatus::Float
                                   : hal::FixStatus::None;
        // 越界或非有限的坐标按未知处理，避免屏上停留在旧位置。
        state.position_valid = state.fix != hal::FixStatus::None && std::fabs(in.latitude) <= 90.0
                               && std::fabs(in.longitude) <= 180.0 && std::isfinite(in.altitude);
        if (state.position_valid) {
            state.latitude = in.latitude;
            state.longitude = in.longitude;
            state.altitude = in.altitude;
        }
        state.satellites_valid = true;
        state.satellites_used = in.satellites_used;
        state.satellites_tracked = in.satellites_tracked;
        state.constellations_valid = in.constellations_valid;
        state.constellations = {in.gps, in.bds, in.glonass, in.galileo, in.sbas, in.qzss, in.irnss};
    }
    (void)publish(state);
}

panel_work_cfg_t
PanelAdapter::effective_work() const {
    return reply(PANEL_REQ_WORK) == Reply::Pending ? info_.request.work : info_.work.cfg;
}

panel_record_cfg_t
PanelAdapter::effective_record() const {
    return reply(PANEL_REQ_RECORD) == Reply::Pending ? info_.request.record : info_.record.cfg;
}

void
PanelAdapter::publish_work() {
    const panel_work_cfg_t cfg = effective_work();
    const panel_ntrip_t& ntrip = info_.ntrip;
    hal::WorkState state;
    state.pending = reply(PANEL_REQ_WORK) == Reply::Pending;
    state.rejected = reply(PANEL_REQ_WORK) == Reply::Rejected;
    state.valid = info_.work.valid || state.pending;
    state.mode = cfg.base ? hal::WorkMode::Base : hal::WorkMode::Rover;
    state.radio_on = cfg.radio_on != 0U;
    state.protocol = code_index(kRadioProtocolCode, cfg.radio_protocol);
    state.channel = cfg.radio_channel < hal::kRadioChannelCount ? cfg.radio_channel : 0U;
    if (cfg.ntrip_server) {
        state.ntrip = hal::NtripRole::Server;
        std::copy(std::begin(ntrip.server_ip), std::end(ntrip.server_ip), state.ntrip_ip.begin());
        copy_text(state.ntrip_mountpoint, ntrip.server_mountpoint);
    } else if (ntrip.client_on) {
        state.ntrip = hal::NtripRole::Client;
        std::copy(std::begin(ntrip.client_ip), std::end(ntrip.client_ip), state.ntrip_ip.begin());
        copy_text(state.ntrip_mountpoint, ntrip.client_mountpoint);
    }
    (void)publish(state);
}

void
PanelAdapter::publish_record() {
    const panel_record_cfg_t cfg = effective_record();
    hal::RecorderState state;
    state.pending = reply(PANEL_REQ_RECORD) == Reply::Pending;
    state.rejected = reply(PANEL_REQ_RECORD) == Reply::Rejected;
    state.valid = info_.record.valid || state.pending;
    state.recording = cfg.on != 0U;
    state.reported_recording = info_.record.cfg.on != 0U;
    state.type = code_index(kRecordTypeCode, cfg.type);
    state.interval = code_index(kRecordIntervalCode, cfg.interval);
    state.space_mb = finite_or_zero(info_.record.space_mb);
    copy_text(state.name, info_.record.name);
    (void)publish(state);
}

void
PanelAdapter::publish_wifi() {
    const panel_wifi_t& in = info_.wifi;
    hal::WifiState state;
    state.valid = in.valid;
    state.available = in.valid && in.switchable;
    state.on = in.on;
    state.pending = reply(PANEL_REQ_WIFI) == Reply::Pending;
    state.station = in.station;
    copy_text(state.ssid, in.ssid);
    std::copy(std::begin(in.ip), std::end(in.ip), state.ip.begin());
    (void)publish(state);
}

void
PanelAdapter::publish_device() {
    hal::ClockState clock;
    const panel_clock_t& time = info_.clock;
    clock.time_valid = time.valid && time.hour < 24U && time.minute < 60U && time.second < 60U;
    if (clock.time_valid) {
        clock.hour = time.hour;
        clock.minute = time.minute;
        clock.second = time.second;
    }
    clock.source = hal::ClockSource::Host;
    clock.uptime_ms = now_ms_; // CLOCK_MONOTONIC，即系统运行时长
    (void)publish(clock);

    hal::BoardState board;
    if (info_.device.valid) {
        copy_text(board.firmware, info_.device.firmware);
        copy_text(board.hardware, info_.device.hardware);
        copy_text(board.build, info_.device.build);
    }
    board.uptime_s = static_cast<uint32_t>(now_ms_ / 1000U);
    board.capabilities.reboot_available = true;
    board.capabilities.wifi_available = true;
    board.capabilities.star_map = true;
    board.capabilities.record_settings = true;
    (void)publish(board);
}

int
PanelAdapter::on_power_on(void* context) {
    auto* self = static_cast<PanelAdapter*>(context);
    if (self->reply(PANEL_REQ_POWER) != Reply::Pending) {
        store::request_power(PANEL_ACTION_ON);
        self->sync();
    }
    // 是否开机由业务决定：不当场确认，等业务上报 PANEL_POWER_ON 后页面才进入启动流程。
    return DeviceObject::RES_UNKNOWN;
}

int
PanelAdapter::on_power(void* context, hal::PowerCommand action) {
    store::request_power(action == hal::PowerCommand::Reboot ? PANEL_ACTION_REBOOT : PANEL_ACTION_OFF);
    static_cast<PanelAdapter*>(context)->sync();
    return DeviceObject::RES_OK;
}

int
PanelAdapter::on_work(void* context, const hal::WorkCommand& command) {
    auto* self = static_cast<PanelAdapter*>(context);
    panel_work_cfg_t cfg = self->effective_work();
    const bool ntrip = command.target == hal::WorkTarget::Ntrip;
    cfg.base = command.target != hal::WorkTarget::Rover;
    cfg.radio_on = !ntrip;
    cfg.ntrip_server = ntrip;
    if (!ntrip) { // 网络基站不使用电台，协议与信道保持原值
        cfg.radio_protocol = kRadioProtocolCode[command.protocol];
        cfg.radio_channel = static_cast<uint8_t>(command.channel);
    }
    store::request_work(cfg);
    self->sync();
    return DeviceObject::RES_OK;
}

int
PanelAdapter::on_recorder(void* context, const hal::RecorderCommand& command) {
    auto* self = static_cast<PanelAdapter*>(context);
    panel_record_cfg_t cfg = self->effective_record();
    cfg.on = command.action == hal::RecordAction::Start;
    if (cfg.on) { // 停止时保留当前设置
        cfg.type = kRecordTypeCode[command.type];
        cfg.interval = kRecordIntervalCode[command.interval];
    }
    store::request_record(cfg);
    self->sync();
    return DeviceObject::RES_OK;
}

int
PanelAdapter::on_wifi(void* context, const hal::WifiCommand& command) {
    store::request_wifi(command.on);
    static_cast<PanelAdapter*>(context)->sync();
    return DeviceObject::RES_OK;
}

void
PanelAdapter::on_init_info(void*, hal::InitInfo& info) {
    constexpr const char* names[] = {"configuration", "recorder", "gnss", "network", "device"};
    constexpr hal::InitStage stages[] = {hal::InitStage::Configuration, hal::InitStage::Services, hal::InitStage::GNSS,
                                         hal::InitStage::Network, hal::InitStage::Finalization};
    static_assert(std::size(names) == hal::kInitializationStepCount);
    static_assert(std::size(stages) == hal::kInitializationStepCount);
    info.name = names[info.step];
    info.stage = stages[info.step];
}

void
PanelAdapter::on_init_poll(void* context, hal::InitPoll& poll) {
    // 每一步等待业务首次上报对应的域。
    const panel_info_t& info = static_cast<PanelAdapter*>(context)->info_;
    const bool reported[] = {info.work.valid, info.record.valid, info.gnss.valid, info.wifi.valid, info.device.valid};
    static_assert(std::size(reported) == hal::kInitializationStepCount);
    const char* detail = "";
    if (reported[poll.step]) {
        poll.status = hal::InitStatus::Ok;
        detail = "reported by Survey";
    } else if (poll.elapsed_ms >= kInitTimeoutMs) {
        poll.status = hal::InitStatus::Failed;
        detail = "no data from Survey";
    } else {
        poll.status = hal::InitStatus::Pending;
    }
    std::snprintf(poll.detail.data(), poll.detail.size(), "%s", detail);
}

} // namespace panel
