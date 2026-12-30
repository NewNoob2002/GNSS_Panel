#include <array>
#include <cmath>
#include <cstddef>
#include "PanelServiceInternal.h"

namespace {

template <size_t N>
bool
is_nul_terminated(const std::array<char, N>& text) {
    return text.back() == '\0';
}

bool
is_valid_enum(hal::PowerCause cause) {
    switch (cause) {
        case hal::PowerCause::User:
        case hal::PowerCause::Host:
        case hal::PowerCause::LowBattery:
        case hal::PowerCause::Forced: return true;
    }
    return false;
}

bool
is_valid_enum(hal::ChargeState charge) {
    switch (charge) {
        case hal::ChargeState::NotCharging:
        case hal::ChargeState::Normal:
        case hal::ChargeState::Fast: return true;
    }
    return false;
}

bool
is_valid_enum(hal::FixStatus fix) {
    switch (fix) {
        case hal::FixStatus::None:
        case hal::FixStatus::Single:
        case hal::FixStatus::Float:
        case hal::FixStatus::Fixed: return true;
    }
    return false;
}

bool
is_valid_enum(hal::ClockSource source) {
    switch (source) {
        case hal::ClockSource::Uptime:
        case hal::ClockSource::Host: return true;
    }
    return false;
}

bool
is_valid_enum(hal::WorkMode mode) {
    switch (mode) {
        case hal::WorkMode::Rover:
        case hal::WorkMode::Base: return true;
    }
    return false;
}

bool
is_valid_enum(hal::NtripRole role) {
    switch (role) {
        case hal::NtripRole::None:
        case hal::NtripRole::Server:
        case hal::NtripRole::Client: return true;
    }
    return false;
}

bool
validate(const hal::PowerState& s) {
    return is_valid_enum(s.cause);
}

bool
validate(const hal::BatteryState& s) {
    return s.level_percent <= 100U && std::isfinite(s.gauge_percent) && s.gauge_percent >= 0.0f
           && s.gauge_percent <= 100.0f && std::isfinite(s.voltage) && std::isfinite(s.temperature)
           && is_valid_enum(s.charge);
}

bool
validate(const hal::GNSSState& s) {
    if (!std::isfinite(s.latitude) || !std::isfinite(s.longitude) || !std::isfinite(s.altitude)
        || !is_valid_enum(s.fix)) {
        return false;
    }
    if (s.position_valid && (s.latitude < -90.0 || s.latitude > 90.0 || s.longitude < -180.0 || s.longitude > 180.0)) {
        return false;
    }
    return true;
}

bool
validate(const hal::ClockState& s) {
    return s.hour < 24U && s.minute < 60U && s.second < 60U && is_valid_enum(s.source);
}

bool
validate(const hal::WorkState& s) {
    return is_valid_enum(s.mode) && s.protocol < hal::kRadioProtocolCount && s.channel < hal::kRadioChannelCount
           && is_valid_enum(s.ntrip) && is_nul_terminated(s.ntrip_mountpoint);
}

bool
validate(const hal::RecorderState& s) {
    return s.type < hal::kRecordTypeCount && s.interval < hal::kRecordIntervalCount && is_nul_terminated(s.name)
           && std::isfinite(s.space_mb);
}

bool
validate(const hal::WifiState& s) {
    return is_nul_terminated(s.ssid);
}

bool
validate(const hal::BoardState& s) {
    // brightness 归本地屏幕所有，publish 阶段忽略该字段。
    return is_nul_terminated(s.firmware) && is_nul_terminated(s.hardware) && is_nul_terminated(s.build);
}

template <class State>
struct DomainSlot {
    bool published = false;
    bool pending_override = false;
    uint64_t generation = 0;
    State value{};

    void
    store(const State& next) {
        value = next;
        published = true;
        pending_override = false;
        ++generation;
    }

    void
    clear() {
        published = false;
        pending_override = false;
        ++generation;
        value = {};
    }
};

struct ServiceState {
    DomainSlot<hal::PowerState> power;
    DomainSlot<hal::BatteryState> battery;
    DomainSlot<hal::GNSSState> gnss;
    DomainSlot<hal::ClockState> clock;
    DomainSlot<hal::WorkState> work;
    DomainSlot<hal::RecorderState> recorder;
    DomainSlot<hal::WifiState> wifi;
    DomainSlot<hal::BoardState> board;
    panel::Handlers handlers{};
    // 归本机屏幕，不随业务的 set_handlers()/reset() 变化。
    int (*brightness)(void*, uint8_t) = nullptr;
    void* brightness_context = nullptr;
};

ServiceState g_state{};

template <class State>
bool
publish_slot(DomainSlot<State>& slot, const State& next) {
    if (!validate(next)) {
        return false;
    }
    slot.store(next);
    return true;
}

template <class State>
bool
read_slot(const DomainSlot<State>& slot, State& out) {
    if (!slot.published) {
        return false;
    }
    out = slot.value;
    return true;
}

template <class State>
bool
read_pending_slot(const DomainSlot<State>& slot, State& out) {
    if (!slot.published) {
        return false;
    }
    out = slot.value;
    if (slot.pending_override) {
        out.pending = true;
    }
    return true;
}

template <class State, class Command>
panel::detail::CommandDispatch
dispatch_pending_command(DomainSlot<State>& slot, int (*handler)(void*, const Command&), const Command& command) {
    if (handler) {
        // 用 generation 检测回调内同步 publish 或 reset，避免覆盖业务最新写入的 pending 状态。
        const uint64_t generation_before = slot.generation;
        const int result = handler(g_state.handlers.context, command);
        if (result == DeviceObject::RES_OK && slot.published && slot.generation == generation_before) {
            slot.pending_override = true;
        }
        return {true, result};
    }
    if (slot.published) {
        return {true, DeviceObject::RES_UNSUPPORT};
    }
    return {};
}

} // namespace

namespace panel {

bool
publish(const hal::PowerState& state) {
    return publish_slot(g_state.power, state);
}

bool
publish(const hal::BatteryState& state) {
    return publish_slot(g_state.battery, state);
}

bool
publish(const hal::GNSSState& state) {
    return publish_slot(g_state.gnss, state);
}

bool
publish(const hal::ClockState& state) {
    return publish_slot(g_state.clock, state);
}

bool
publish(const hal::WorkState& state) {
    return publish_slot(g_state.work, state);
}

bool
publish(const hal::RecorderState& state) {
    return publish_slot(g_state.recorder, state);
}

bool
publish(const hal::WifiState& state) {
    return publish_slot(g_state.wifi, state);
}

bool
publish(const hal::BoardState& state) {
    return publish_slot(g_state.board, state);
}

bool
set_handlers(const Handlers& handlers) {
    if ((handlers.init_info == nullptr) != (handlers.init_poll == nullptr)) {
        return false;
    }
    g_state.handlers = handlers;
    return true;
}

void
reset() {
    g_state.power.clear();
    g_state.battery.clear();
    g_state.gnss.clear();
    g_state.clock.clear();
    g_state.work.clear();
    g_state.recorder.clear();
    g_state.wifi.clear();
    g_state.board.clear();
    g_state.handlers = {};
}

void
set_brightness_output(int (*apply)(void* context, uint8_t percent), void* context) {
    g_state.brightness = apply;
    g_state.brightness_context = context;
}

namespace detail {

bool
read(hal::PowerState& out) {
    return read_slot(g_state.power, out);
}

bool
read(hal::BatteryState& out) {
    return read_slot(g_state.battery, out);
}

bool
read(hal::GNSSState& out) {
    return read_slot(g_state.gnss, out);
}

bool
read(hal::ClockState& out) {
    return read_slot(g_state.clock, out);
}

bool
read(hal::WorkState& out) {
    return read_pending_slot(g_state.work, out);
}

bool
read(hal::RecorderState& out) {
    return read_pending_slot(g_state.recorder, out);
}

bool
read(hal::WifiState& out) {
    return read_pending_slot(g_state.wifi, out);
}

bool
read(hal::BoardState& out) {
    return read_slot(g_state.board, out);
}

PowerDispatch
dispatch_power_on() {
    if (g_state.handlers.power_on) {
        return {true, g_state.handlers.power_on(g_state.handlers.context) == DeviceObject::RES_OK};
    }
    if (g_state.power.published) {
        return {true, false};
    }
    return {};
}

PowerDispatch
dispatch_power(hal::PowerCommand action) {
    if (g_state.handlers.power) {
        return {true, g_state.handlers.power(g_state.handlers.context, action) == DeviceObject::RES_OK};
    }
    if (g_state.power.published) {
        return {true, false};
    }
    return {};
}

CommandDispatch
dispatch_work(const hal::WorkCommand& command) {
    return dispatch_pending_command(g_state.work, g_state.handlers.work, command);
}

CommandDispatch
dispatch_recorder(const hal::RecorderCommand& command) {
    return dispatch_pending_command(g_state.recorder, g_state.handlers.recorder, command);
}

CommandDispatch
dispatch_wifi(const hal::WifiCommand& command) {
    return dispatch_pending_command(g_state.wifi, g_state.handlers.wifi, command);
}

CommandDispatch
dispatch_brightness(uint8_t percent) {
    if (g_state.brightness) {
        return {true, g_state.brightness(g_state.brightness_context, percent)};
    }
    return {};
}

bool
dispatch_init_info(hal::InitInfo& info) {
    if (!g_state.handlers.init_info) {
        return false;
    }
    g_state.handlers.init_info(g_state.handlers.context, info);
    return true;
}

bool
dispatch_init_poll(hal::InitPoll& poll) {
    if (!g_state.handlers.init_poll) {
        return false;
    }
    g_state.handlers.init_poll(g_state.handlers.context, poll);
    return true;
}

} // namespace detail
} // namespace panel
