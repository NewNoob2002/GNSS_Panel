#include "PanelStore.h"

#include <mutex>

namespace {

std::mutex g_mutex;
panel_info_t g_info{};
uint32_t g_version = 0;

// 锁内只做内存拷贝，不调用外部代码。
template <class T>
void
write(T panel_info_t::* field, const T* value) {
    if (!value) {
        return;
    }
    const std::lock_guard<std::mutex> lock(g_mutex);
    g_info.*field = *value;
    ++g_version;
}

template <class T>
void
request(panel_req_t which, T panel_request_t::* field, const T& value) {
    const std::lock_guard<std::mutex> lock(g_mutex);
    g_info.request.*field = value;
    uint32_t& seq = g_info.request.seq[which];
    if (++seq == 0U) {
        seq = 1U;
    }
    ++g_version;
}

} // namespace

extern "C" {

void
panel_set_power(const panel_power_t* value) {
    write(&panel_info_t::power, value);
}

void
panel_set_battery(const panel_battery_t* value) {
    write(&panel_info_t::battery, value);
}

void
panel_set_gnss(const panel_gnss_t* value) {
    write(&panel_info_t::gnss, value);
}

void
panel_set_work(const panel_work_t* value) {
    write(&panel_info_t::work, value);
}

void
panel_set_ntrip(const panel_ntrip_t* value) {
    write(&panel_info_t::ntrip, value);
}

void
panel_set_record(const panel_record_t* value) {
    write(&panel_info_t::record, value);
}

void
panel_set_wifi(const panel_wifi_t* value) {
    write(&panel_info_t::wifi, value);
}

void
panel_set_clock(const panel_clock_t* value) {
    write(&panel_info_t::clock, value);
}

void
panel_set_device(const panel_device_t* value) {
    write(&panel_info_t::device, value);
}

void
panel_get_request(panel_request_t* out) {
    if (!out) {
        return;
    }
    const std::lock_guard<std::mutex> lock(g_mutex);
    *out = g_info.request;
}

void
panel_ack(panel_req_t which, uint32_t seq, int32_t result) {
    if (static_cast<unsigned>(which) >= PANEL_REQ_COUNT || seq == 0U) {
        return;
    }
    const std::lock_guard<std::mutex> lock(g_mutex);
    if (seq != g_info.request.seq[which]) {
        return; // 用户已发出更新的请求
    }
    g_info.ack[which] = {seq, result};
    ++g_version;
}

} // extern "C"

namespace panel::store {

uint32_t
version() {
    const std::lock_guard<std::mutex> lock(g_mutex);
    return g_version;
}

uint32_t
snapshot(panel_info_t& out) {
    const std::lock_guard<std::mutex> lock(g_mutex);
    out = g_info;
    return g_version;
}

void
request_work(const panel_work_cfg_t& value) {
    request(PANEL_REQ_WORK, &panel_request_t::work, value);
}

void
request_record(const panel_record_cfg_t& value) {
    request(PANEL_REQ_RECORD, &panel_request_t::record, value);
}

void
request_wifi(bool on) {
    request(PANEL_REQ_WIFI, &panel_request_t::wifi_on, static_cast<uint8_t>(on));
}

void
request_power(panel_power_action_t action) {
    request(PANEL_REQ_POWER, &panel_request_t::power, static_cast<uint8_t>(action));
}

} // namespace panel::store
