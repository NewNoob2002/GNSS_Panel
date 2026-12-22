// HC32 带屏产品：共享 LVGL 应用 + AppPlatform（固件路径）的主机回归。
// 使用固件 lv_conf.h（96 KB LVGL 内存池）并让 C++ new 走 LVGL 池（lvgl_new.cpp），核对领域状态与内存峰值；
// 主机指针为 8 字节，测得峰值高于 32 位单片机，结论偏保守。
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <HAL.h>
#include <delay.h>
#include <gpio.h>
#include "App.h"
#include "AppPlatform.h"
#include "Charger.h"
#include "HAL/Def/HAL_Board.h"
#include "I18n.h"
#include "KeyTiming.h"
#include "SystemState.h"
#include "UI/Common/PageStyle.h"
#include "UI/Resource/ResourcePool.h"
#include "UI/ShutdownHint.h"
#include "hal_device_checks.h"
#include "lvgl_private.h"
void check_domain_devices();

namespace {
constexpr int kWidth = 294;
constexpr int kHeight = 126;
constexpr uint32_t kMinFreeBytes = 8U * 1024U; // 96 KB 池至少保留的余量
uint32_t now = 0;
bool power_key = false;
bool function_key = false;
int power_on_requests = 0;
int pin_levels[32] = {};
int reset_reason = RESET;
int standby_calls = 0, charger_power_on_calls = 0;
uint8_t display_brightness = 255;
bool probe_battery_gauge = true, probe_charger = true; // SystemLoading 重新探测 I2C 时的应答
uint16_t draw_pixels[kWidth * 20];
uint16_t frame[kWidth * kHeight];
uint32_t peak_used = 0;
size_t peak_nodes = 0, peak_service_timers = 0, peak_ui_timers = 0;
constexpr size_t provider_count = 0
#define DP_DEF(Name) +1
#include "DataProc_NodeList.inc"
#undef DP_DEF
    ;

void
flush(lv_display_t* driver, const lv_area_t* area, uint8_t* pixels) {
    const auto* colors = reinterpret_cast<const uint16_t*>(pixels);
    for (int y = area->y1; y <= area->y2; ++y) {
        for (int x = area->x1; x <= area->x2; ++x) {
            frame[y * kWidth + x] = *colors++;
        }
    }
    lv_display_flush_ready(driver);
}

// 与固件主循环相同的顺序：App_Update() 后 lv_timer_handler()。
void
run(uint32_t ms, bool update_power = true) {
    for (uint32_t elapsed = 0; elapsed < ms; elapsed += 5) {
        now += 5;
        if (update_power) {
            HAL::HAL_Update();
        }
        App_Update();
        const size_t nodes = DataProc::Broker()->getNodeNumber();
        if (nodes > peak_nodes) {
            peak_nodes = nodes;
        }
        lv_timer_handler();
        size_t service_timers = 0, ui_timers = 0;
#define DP_DEF(Name) service_timers += DataProc::Broker()->search(#Name)->hasTimer() ? 1U : 0U;
#include "DataProc_NodeList.inc"
#undef DP_DEF
        for (auto* timer = lv_timer_get_next(nullptr); timer; timer = lv_timer_get_next(timer)) {
            ++ui_timers;
        }
        if (service_timers > peak_service_timers) {
            peak_service_timers = service_timers;
        }
        if (ui_timers > peak_ui_timers) {
            peak_ui_timers = ui_timers;
        }
    }
    lv_mem_monitor_t monitor;
    lv_mem_monitor(&monitor);
    if (monitor.max_used > peak_used) {
        peak_used = monitor.max_used;
    }
}

const char*
page() {
    return App_Get()->current_page();
}

bool
on_page(const char* name) {
    return page() && std::strcmp(page(), name) == 0;
}

lv_obj_t*
find_text(lv_obj_t* root, const char* text) {
    if (lv_obj_is_hidden(root)) {
        return nullptr;
    }
    if (lv_obj_check_type(root, &lv_label_class) && std::strstr(lv_label_get_text(root), text)) {
        return root;
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
        if (auto* found = find_text(lv_obj_get_child(root, static_cast<int32_t>(i)), text)) {
            return found;
        }
    }
    return nullptr;
}

lv_obj_t*
shutdown_hint() {
    return find_text(lv_layer_top(), i18n::text(i18n::TextId::ForcedShutdownHold));
}

int32_t
hint_progress(lv_obj_t* label) {
    assert(label);
    auto* banner = lv_obj_get_parent(label);
    auto* track = lv_obj_get_child(banner, 1);
    assert(!lv_obj_is_clickable(banner) && !lv_obj_get_group(banner));
    lv_obj_update_layout(banner);
    return lv_obj_get_width(lv_obj_get_child(track, 0)) * 100 / lv_obj_get_width(track);
}

void
check_hint_text(lv_obj_t* label) {
    assert(label);
    const auto* text = lv_label_get_text(label);
    const auto* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    for (uint32_t offset = 0; text[offset];) {
        const auto codepoint = lv_text_encoded_next(text, &offset);
        if (codepoint == '\n')
            continue;
        lv_font_glyph_dsc_t glyph{};
        assert(lv_font_get_glyph_dsc(font, &glyph, codepoint, 0) && !glyph.is_placeholder);
    }
    lv_obj_update_layout(label);
    lv_point_t size;
    lv_text_get_size(&size, text, font, lv_obj_get_style_text_letter_space(label, LV_PART_MAIN), 0,
                     LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    assert(size.x <= lv_obj_get_width(label) && size.y <= lv_obj_get_height(label));
    lv_area_t label_area, track_area;
    lv_obj_get_coords(label, &label_area);
    lv_obj_get_coords(lv_obj_get_sibling(label, 1), &track_area);
    assert(label_area.y2 < track_area.y1 && label_area.x1 >= 0 && label_area.x2 < kWidth);
}

void
capture_frame(lv_display_t* display, const char* output, const char* name) {
    if (!output)
        return;
    lv_refr_now(display);
    const auto path = std::string(output) + "/" + name + ".ppm";
    auto* file = std::fopen(path.c_str(), "wb");
    assert(file);
    assert(std::fprintf(file, "P6\n%d %d\n255\n", kWidth, kHeight) > 0);
    for (const auto pixel : frame) {
        const unsigned char rgb[] = {static_cast<unsigned char>(((pixel >> 11) & 31) * 255 / 31),
                                     static_cast<unsigned char>(((pixel >> 5) & 63) * 255 / 63),
                                     static_cast<unsigned char>((pixel & 31) * 255 / 31)};
        assert(std::fwrite(rgb, 1, sizeof(rgb), file) == sizeof(rgb));
    }
    assert(std::fclose(file) == 0);
}

lv_obj_t*
find_image(lv_obj_t* root, const void* source) {
    if (lv_obj_check_type(root, &lv_image_class) && lv_image_get_src(root) == source) {
        return root;
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
        if (auto* found = find_image(lv_obj_get_child(root, static_cast<int32_t>(i)), source)) {
            return found;
        }
    }
    return nullptr;
}

// 固件设备路径也以五个短线反馈亮度，不能残留百分比文字。
void
check_brightness_segments(lv_obj_t* hero, unsigned filled) {
    assert(lv_obj_get_child_count(hero) == 7 && !find_text(hero, "%"));
    lv_obj_update_layout(hero);
    lv_area_t bounds, title;
    lv_obj_get_coords(hero, &bounds);
    lv_obj_get_coords(lv_obj_get_child(hero, 1), &title);
    unsigned actual = 0;
    for (unsigned i = 0; i < 5; ++i) {
        auto* segment = lv_obj_get_child(hero, static_cast<int32_t>(i + 2));
        assert(lv_obj_get_width(segment) == 10 && lv_obj_get_height(segment) == 4);
        lv_area_t area;
        lv_obj_get_coords(segment, &area);
        assert(area.x1 > bounds.x1 && area.x2 < bounds.x2 && area.y1 > title.y2 && area.y2 < bounds.y2);
        const bool on = lv_color_eq(lv_obj_get_style_bg_color(segment, LV_PART_MAIN), page::style::kAccent);
        assert(on == (i < filled));
        actual += on;
    }
    assert(actual == filled);
}

// 待机页开机进度环的当前值（%）。
int
startup_progress(lv_obj_t* root) {
    if (lv_obj_check_type(root, &lv_arc_class)) {
        return lv_arc_get_value(root);
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
        if (const int value = startup_progress(lv_obj_get_child(root, static_cast<int32_t>(i))); value >= 0) {
            return value;
        }
    }
    return -1;
}

// 状态栏 SD 图标是否以录制色显示。
bool
status_recording() {
    auto* sd = find_image(lv_layer_top(), resource_pool::get_image("ui_sd_card"));
    assert(sd);
    return lv_color_to_u32(lv_obj_get_style_image_recolor(sd, LV_PART_MAIN)) == lv_color_to_u32(page::style::kInfo);
}

void
choose(i18n::TextId id) {
    for (unsigned step = 0; step < 8 && !find_text(App_Get()->focused(), i18n::text(id)); ++step) {
        App_Get()->on_input(App::InputAction::NextFocus);
    }
    assert(find_text(App_Get()->focused(), i18n::text(id)));
}

void
reset_system_info() {
    State::Reset();
    BoardInfo_t& board = State::Board();
    std::snprintf(board.software_version, sizeof(board.software_version), "V0.0.0");
    std::snprintf(board.hardware_version, sizeof(board.hardware_version), "TEST");
    board.online_device.bq40z50 = true;
    board.online_device.mp2762 = true;
    State::Power().batteryInfo.sample_valid = true;
    State::Power().batteryInfo.Percent = 70;
    State::Power().batteryInfo.Voltage_f = 7.8f;
    State::Power().batteryInfo.Temp_f = 30.0f;
    State::Power().batteryInfo.current_ma = 1600;
    State::Power().batteryInfo.current_valid = true;
    State::Host().position.coordinate_status = position_fix;
    State::Host().position.satellite_number_used = 12;
    State::Host().online = true; // 主控已在通信：加载页第 5 步立即通过
}

/** Model charger outputs while running the real firmware power policy. */
class TestCharger final : public HAL::Charger {
  public:
    /** Identify the virtual charger. */
    const char*
    name() const override {
        return "Test";
    }

    /** Keep board initialization independent of this power sequencing test. */
    void
    begin(BatteryInfo_t&) override {}

    /** Count standby entry without touching charger hardware. */
    void
    enter_standby() override {
        ++standby_calls;
    }

    /** Count output restoration after power-on acceptance. */
    void
    power_on() override {
        ++charger_power_on_calls;
    }

    /** Leave the explicitly seeded battery sample unchanged. */
    void
    update(BatteryInfo_t&) override {}

  protected:
    /** Accept charger enable changes on the virtual board. */
    bool
    apply_enabled(bool, BatteryInfo_t&) override {
        return true;
    }
};

/** Finish the Startup hold in the cold-boot wait, keeping the rail off until it returns. */
void
cold_boot_idle() {
    run(5);
    assert(now < 6000);
    assert(gpio_read(POWER_CONTROL_PIN) == GPIO_LOW);
    if (systemInfo.power.panel_power_on) {
        assert(hal_test::snapshot<dp::Power>().platform.powered_on);
    }
}

/** Resume through the actual Startup hold and verify loading before reaching the home page. */
void
hal_power_on_and_boot() {
    assert(on_page("Pages/Startup"));
    const int before = power_on_requests;
    power_key = true;
    run(1500);
    assert(power_on_requests == before && !systemInfo.power.panel_power_on);
    assert(on_page("Pages/Startup") && gpio_read(POWER_CONTROL_PIN) == GPIO_LOW);
    power_key = false;
    run(100); // 进度尚未归零时重新按下，驻留恢复也必须重新计满 2 s。
    assert(startup_progress(lv_screen_active()) > 0);
    power_key = true;
    run(1995);
    assert(power_on_requests == before && !systemInfo.power.panel_power_on);
    assert(on_page("Pages/Startup") && gpio_read(POWER_CONTROL_PIN) == GPIO_LOW);
    run(300);
    assert(power_on_requests == before + 1 && systemInfo.power.panel_power_on);
    assert(on_page("Pages/SystemLoading") && gpio_read(POWER_CONTROL_PIN) == GPIO_HIGH);
    power_key = false;
    assert(!systemInfo.host.online); // 驻留恢复清除主控数据，随后模拟重新通信。
    State::Host().online = true;
    run(7500);
    assert(on_page("Pages/Dialplate"));
}

/** Complete a real HAL shutdown with external power keeping the MCU alive in standby. */
void
hal_enter_standby() {
    State::Power().ExternalPower = 1;
    State::Power().Force_ShutDown = true;
    HAL::Power_PowerOffMonitor();
    assert(systemInfo.power.ShutdownComplete && !systemInfo.power.panel_power_on);
    assert(gpio_read(POWER_CONTROL_PIN) == GPIO_LOW);
    power_key = false;
    run(800);
    assert(on_page("Pages/Startup"));
}
void
check_shutdown_hint_gestures(lv_display_t* display, const char* output) {
    // 首页满 1 s 显示，松手在下一次物理采样立刻隐藏，且不把这次长按作为单击。
    const auto* initial_focus = App_Get()->focused();
    function_key = true;
    run(1000);
    assert(!shutdown_hint());
    run(5);
    assert(hint_progress(shutdown_hint()) == 0);
    run(900);
    assert(hint_progress(shutdown_hint()) > 50);
    check_hint_text(shutdown_hint());
    capture_frame(display, output, "shutdown-hint-en");
    assert(dp::Settings::notify(*DataProc::Broker()->mainNode(), {i18n::Language::Russian}) == DataNode::RES_OK);
    run(60);
    check_hint_text(shutdown_hint());
    capture_frame(display, output, "shutdown-hint-ru");
    assert(dp::Settings::notify(*DataProc::Broker()->mainNode(), {i18n::Language::English}) == DataNode::RES_OK);
    function_key = false;
    run(5);
    assert(!shutdown_hint());
    run(400);
    assert(on_page("Pages/Dialplate") && App_Get()->focused() == initial_focus);

    // 在提示阈值前松手仍按普通单击处理。
    function_key = true;
    run(1000);
    assert(!shutdown_hint());
    function_key = false;
    run(50);
    assert(!shutdown_hint() && App_Get()->focused() != initial_focus);

    // 推页动画跨过 1 s 门槛。按压起点来自 HAL，和被动画取消的页面手势无关。
    function_key = true;
    run(900);
    assert(!shutdown_hint());
    assert(App_Get()->show_page("Pages/WorkSettings"));
    run(105);
    assert(hint_progress(shutdown_hint()) == 0);
    run(600);
    assert(hint_progress(shutdown_hint()) == 40 && on_page("Pages/WorkSettings"));
    function_key = false;
    run(350);
    assert(!shutdown_hint());

    // 双击窗口内开始的第二击如已显示提示，松手既不切焦点也不返回。
    const auto* work_focus = App_Get()->focused();
    function_key = true;
    run(40);
    function_key = false;
    run(45);
    function_key = true;
    run(1200);
    assert(shutdown_hint() && App_Get()->focused() == work_focus);
    function_key = false;
    run(400);
    assert(!shutdown_hint() && on_page("Pages/WorkSettings") && App_Get()->focused() == work_focus);

    // 取消输入后反复读取仍然按住的电平，直至松手也不恢复提示或手势。
    function_key = true;
    run(1100);
    assert(shutdown_hint());
    App_Get()->cancel_input();
    assert(!shutdown_hint());
    run(100);
    assert(!shutdown_hint());
    // 只有 UI 采到一次松手时，HAL 仍把它视为同一次按压。
    function_key = false;
    run(5, false);
    function_key = true;
    run(5, false);
    assert(!shutdown_hint());
    function_key = false;
    run(400);
    assert(on_page("Pages/WorkSettings") && App_Get()->focused() == work_focus);
    assert(App_Get()->back());
    run(800);
}
} // namespace

extern "C" uint32_t
millis(void) {
    return now;
}

/** 读取虚拟板上独立的 Power 键与主控供电电平。 */
int
gpio_read(gpio_pin_t pin) {
    if (pin == POWER_KEY_PIN)
        return power_key ? GPIO_HIGH : GPIO_LOW;
    if (pin == FUNCTION_KEY_PIN)
        return function_key ? GPIO_LOW : GPIO_HIGH;
    return pin_levels[pin];
}

/** 记录固件的输出电平写入。 */
void
gpio_write(gpio_pin_t pin, uint32_t value) {
    pin_levels[pin] = value == GPIO_HIGH;
}

/** 应用 Power_Init 指定的初始电平。 */
void
gpio_set_mode(gpio_pin_t pin, gpio_mode_t, uint8_t value) {
    gpio_write(pin, value);
}

/** 翻转虚拟输出电平。 */
void
gpio_toggle(gpio_pin_t pin) {
    pin_levels[pin] ^= 1U;
}

/** Return the seeded reset reason. */
en_flag_status_t
RMU_GetStatus(int) {
    return reset_reason;
}

/** Clear the virtual reset flags after firmware reads them. */
void
RMU_ClearStatus() {
    reset_reason = RESET;
}

/** Run the real firmware power monitor before the application update. */
void
HAL::Display_SetBrightness(uint8_t value) {
    display_brightness = value;
}

void
HAL::HAL_Update() {
    Power_PowerOffMonitor();
    Key_Update();
}

/** Supply the virtual charger for real HAL power sequencing. */
HAL::Charger&
HAL::Charger_Get() {
    static TestCharger charger;
    return charger;
}

extern "C" bool __real__ZN3HAL15Power_RequestOnEv();

/** Count UI requests while preserving the real HAL implementation and return value. */
extern "C" bool
__wrap__ZN3HAL15Power_RequestOnEv() {
    ++power_on_requests;
    return __real__ZN3HAL15Power_RequestOnEv();
}

bool
HAL::I2C_ProbeDevice(unsigned char address) {
    return address == 0x0B ? probe_battery_gauge : address == 0x5C && probe_charger;
}

int
main(int argc, char** argv) {
    assert(argc <= 2);
    lv_init();
    lv_tick_set_cb(millis);
    lv_display_t* display = lv_display_create(kWidth, kHeight);
    assert(display);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, draw_pixels, NULL, sizeof(draw_pixels), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);

    check_domain_devices();
    // 五档百分比保持领域语义，真实 Board 命令必须把感知映射值送到显示 HAL。
    constexpr uint8_t panel_values[] = {0x33, 0x53, 0x7F, 0xB8, 0xFF};
    auto* board = hal_test::device(hal::names::Board);
    assert(hal_test::read<hal::BoardState>(hal::names::Board).brightness == 100);
    for (unsigned level = 0; level < 5; ++level) {
        const auto percent = static_cast<uint8_t>((level + 1U) * 20U);
        assert(hal::brightness_panel_value(percent) == panel_values[level]);
        if (level) {
            assert(panel_values[level] > panel_values[level - 1]);
        }
        const int result = hal::write(board, hal::BrightnessCommand{percent});
        assert(result == DeviceObject::RES_OK);
        assert(display_brightness == panel_values[level]);
        assert(hal_test::read<hal::BoardState>(hal::names::Board).brightness == percent);
    }
    assert(display_brightness == 0xFF);
    for (unsigned percent = 0; percent <= 255; ++percent) {
        if (percent == 20 || percent == 40 || percent == 60 || percent == 80 || percent == 100) {
            continue;
        }
        const int result = hal::write(board, hal::BrightnessCommand{static_cast<uint8_t>(percent)});
        assert(result == DeviceObject::RES_PARAM_ERROR);
        assert(display_brightness == 0xFF);
        assert(hal_test::read<hal::BoardState>(hal::names::Board).brightness == 100);
    }
    reset_system_info();
    HAL::Power_Init();
    HAL::Key_Init();
    assert(gpio_read(POWER_CONTROL_PIN) == GPIO_LOW);
    // 冷启动：界面开始轮询时键已按下，进度必须从这次按压开始计。
    power_key = true;
    App_Init();
    run(1000);
    assert(on_page("Pages/Startup"));
    assert(!find_text(lv_screen_active(), "DEMO")); // 真实数据不显示 DEMO 标记
    assert(startup_progress(lv_screen_active()) >= 30);

    run(500);
    assert(power_on_requests == 0 && gpio_read(POWER_CONTROL_PIN) == GPIO_LOW);
    power_key = false; // 约 1.5 s 松开，再在回退动画结束前重新按下。
    run(100);
    assert(on_page("Pages/Startup") && startup_progress(lv_screen_active()) > 0);
    assert(power_on_requests == 0 && !systemInfo.power.panel_power_on);
    assert(!hal_test::snapshot<dp::Power>().platform.powered_on && gpio_read(POWER_CONTROL_PIN) == GPIO_LOW);
    power_key = true;
    run(1995);
    assert(power_on_requests == 0 && !systemInfo.power.panel_power_on);
    assert(on_page("Pages/Startup") && gpio_read(POWER_CONTROL_PIN) == GPIO_LOW);
    HAL::Power_OnCheck(cold_boot_idle);
    assert(power_on_requests == 1 && systemInfo.power.panel_power_on);
    assert(gpio_read(POWER_CONTROL_PIN) == GPIO_HIGH && charger_power_on_calls == 1 && standby_calls == 1);
    power_key = false;
    run(300);
    assert(on_page("Pages/SystemLoading"));
    run(7500);
    assert(on_page("Pages/Dialplate"));

    // 逐页进入并返回，检查导航与内存。
    const char* pages[] = {"Pages/WorkSettings", "Pages/RecordConfig", "Pages/SystemInfos", "Pages/SystemDash"};
    assert(!App_Get()->show_page("Pages/SystemSettings"));
    for (const char* name : pages) {
        assert(App_Get()->show_page(name));
        run(800);
        assert(on_page(name));
        if (std::strcmp(name, "Pages/SystemInfos") == 0) {
            auto* first = App_Get()->focused();
            auto* root = lv_obj_get_parent(first);
            assert(lv_obj_get_parent(root) == lv_screen_active());
            auto* group = lv_group_get_default();
            assert(lv_group_get_obj_count(group) == 6 && first == lv_group_get_obj_by_index(group, 0));
            assert(find_text(root, i18n::text(i18n::TextId::SystemWorkTitle)));
            assert(find_text(root, "1 / 6"));
            assert(!find_text(root, "DEMO"));
            App_Get()->on_input(App::InputAction::NextFocus);
            assert(App_Get()->focused() == lv_group_get_obj_by_index(group, 1));
            assert(find_text(root, i18n::text(i18n::TextId::SystemGpsTitle)));
            assert(find_text(root, "2 / 6"));
            function_key = true;
            run(1100);
            assert(shutdown_hint() && find_text(root, "2 / 6"));
            function_key = false;
            run(400);
            assert(!shutdown_hint() && on_page(name) && find_text(root, "2 / 6"));
            function_key = true;
            run(50);
            function_key = false;
            run(400);
            assert(on_page(name) && find_text(root, "3 / 6"));
            App_Get()->on_input(App::InputAction::PreviousFocus);
            App_Get()->on_input(App::InputAction::PreviousFocus);
            assert(App_Get()->focused() == first);
            assert(find_text(root, i18n::text(i18n::TextId::SystemWorkTitle)));
            App_Get()->on_input(App::InputAction::Confirm);
        } else {
            assert(App_Get()->back());
        }
        run(800);
        assert(on_page("Pages/Dialplate"));
    }
    assert(App_Get()->show_page("Pages/StarMap") == (PRODUCT_PAGE_STAR_MAP != 0));
    run(800);
    if (PRODUCT_PAGE_STAR_MAP) {
        assert(App_Get()->back());
        run(800);
    }
    assert(on_page("Pages/Dialplate"));

    // 设备数据：主控上报的编码 -> 页面选项索引；定长字段可能不以 NUL 结尾。
    HostReport_t& host = State::Host();
    const PanelRequest_t& request = systemInfo.request;
    host.work.work_mode = rover_mode;
    host.work.radio_status = On_Off_Status_ON;
    host.work.radio_protocol = 5; // TRANSEOT，索引 3
    host.work.radio_channel = 5;
    host.record.record_type = 2;        // Rinex3.02，索引 1
    host.record.record_interval = 0x01; // 60 min，索引 2
    std::memcpy(host.record.record_name, "ABCDEFGHIJKLMNOP", sizeof(host.record.record_name));
    std::snprintf(State::Board().hardware_version, sizeof(systemInfo.board.hardware_version), "V1.5");
    run(1000); // Version 节点按 1000 ms 拉取版本信息。
    {
        const auto work = hal_test::snapshot<dp::Work>();
        const auto record = hal_test::snapshot<dp::Recorder>();
        const auto board = hal_test::snapshot<dp::Version>();
        const auto battery = hal_test::snapshot<dp::Battery>();
        assert(work.mode == hal::WorkMode::Rover && work.radio_on);
        assert(work.protocol == 3 && work.channel == 5);
        assert(work.ntrip == hal::NtripRole::None);
        assert(record.type == 1 && record.interval == 2 && !record.recording);
        assert(std::strcmp(record.name.data(), "ABCDEFGHIJKLMNOP") == 0);
        assert(std::strcmp(board.hardware.data(), "V1.5") == 0);
        assert(battery.valid && battery.voltage == 7.8f);
        assert(battery.current_valid && battery.current_ma == 1600);
    }

    // 选择预设仅改草稿，点击 Apply 才下发；发出后留页等待主控读走。
    assert(App_Get()->show_page("Pages/WorkSettings"));
    run(800);
    App_Get()->on_input(App::InputAction::Confirm); // Radio rover -> Radio base
    assert(!request.work_pending);
    choose(i18n::TextId::Apply);
    App_Get()->on_input(App::InputAction::Confirm);
    run(800);
    assert(on_page("Pages/WorkSettings"));
    {
        const WorkConfig_t work = State::Effective_Work();
        assert(request.work_pending && work.work_mode == autobase_mode && work.radio_mode == radio_mode_tx);
        assert(work.radio_protocol == 5 && work.radio_channel == 5 && work.gprs_status == On_Off_Status_OFF);
    }
    assert(host.work.work_mode == rover_mode);
    assert(hal_test::snapshot<dp::Work>().pending);
    assert(find_text(lv_screen_active(), i18n::text(i18n::TextId::RequestWaiting)));
    State::Confirm_Work(State::Work_Revision());
    run(600);
    assert(!hal_test::snapshot<dp::Work>().pending && host.work.work_mode == autobase_mode);
    assert(find_text(lv_screen_active(), i18n::text(i18n::TextId::RequestReceived)));
    assert(App_Get()->back());
    run(800);

    // 网络基站不需要电台字段，选择后同样通过 Apply 下发。
    assert(App_Get()->show_page("Pages/WorkSettings"));
    run(800);
    App_Get()->on_input(App::InputAction::Confirm); // Radio base -> Network base
    assert(lv_group_get_obj_count(lv_group_get_default()) == 3);
    choose(i18n::TextId::Apply);
    App_Get()->on_input(App::InputAction::Confirm);
    run(800);
    {
        const WorkConfig_t work = State::Effective_Work();
        assert(request.work_pending && work.radio_status == On_Off_Status_OFF);
        assert(work.gprs_status == On_Off_Status_ON && work.NtripServer_status == On_Off_Status_ON);
    }
    assert(hal_test::snapshot<dp::Work>().ntrip == hal::NtripRole::Server && !hal_test::snapshot<dp::Work>().radio_on);
    State::Confirm_Work(State::Work_Revision());
    run(600);
    assert(App_Get()->back());
    run(800);
    host.work.radio_channel = 0;
    run(600);
    assert(App_Get()->show_page("Pages/WorkSettings"));
    run(800);
    App_Get()->on_input(App::InputAction::Confirm); // Network -> Radio rover
    choose(i18n::TextId::Apply);
    App_Get()->on_input(App::InputAction::Confirm);
    run(800);
    assert(on_page("Pages/WorkSettings") && !request.work_pending);
    assert(find_text(lv_screen_active(), i18n::text(i18n::TextId::SelectChannel)));
    capture_frame(display, argv[1], "work-settings-error-en");
    assert(App_Get()->back());
    run(800);

    // RecordConfig：开始与停止都是单击（Confirm）；Commit 同样有效，等待期间不重复发送。
    assert(App_Get()->show_page("Pages/RecordConfig"));
    run(800);
    assert(find_text(App_Get()->focused(), i18n::text(i18n::TextId::StartupStart)));
    assert(!request.record_op && !request.record_settings_pending);
    App_Get()->on_input(App::InputAction::Confirm);
    {
        const RecordInfo_t record = State::Effective_Record();
        assert(record.record_status == On_Off_Status_ON && request.record_op && request.record_settings_pending);
        assert(record.record_type == 2 && record.record_interval == 0x01);
    }
    assert(hal_test::snapshot<dp::Recorder>().recording && hal_test::snapshot<dp::Recorder>().pending);
    assert(find_text(lv_screen_active(), i18n::text(i18n::TextId::RequestWaiting)));
    run(400);
    assert(!status_recording()); // 主控确认前状态栏仍按实际（未录制）显示
    const auto revision = State::Record_Revision();
    App_Get()->on_input(App::InputAction::Commit);
    assert(State::Record_Revision() == revision);
    State::Confirm_Record(State::Record_Revision(), true);
    run(600);
    assert(!hal_test::snapshot<dp::Recorder>().pending && status_recording());
    assert(host.record.record_status == On_Off_Status_ON && !request.record_op);
    choose(i18n::TextId::Stop);
    App_Get()->on_input(App::InputAction::Confirm);
    assert(State::Effective_Record().record_status == On_Off_Status_OFF && request.record_settings_pending);
    run(400);
    assert(status_recording()); // 停止请求确认前，状态栏仍显示录制中
    State::Confirm_Record(State::Record_Revision(), true);
    run(600);
    assert(!status_recording() && host.record.record_status == On_Off_Status_OFF);
    assert(App_Get()->back());
    run(800);
    assert(on_page("Pages/Dialplate"));

    // 亮度通过真实页面与 Board 设备到达显示 HAL，返回页面后保持设置。
    assert(App_Get()->show_page("Pages/SystemDash"));
    run(800);
    choose(i18n::TextId::BrightnessTitle);
    for (uint8_t percent : {20, 40, 60, 80, 100, 20}) {
        App_Get()->on_input(App::InputAction::Confirm);
        assert(hal_test::snapshot<dp::Settings>().brightness == percent);
        assert(display_brightness == panel_values[percent / 20U - 1U]);
        check_brightness_segments(App_Get()->focused(), percent / 20U);
    }
    assert(App_Get()->back());
    run(800);
    assert(App_Get()->show_page("Pages/SystemDash"));
    run(800);
    choose(i18n::TextId::BrightnessTitle);
    auto* brightness_hero = App_Get()->focused();
    assert(lv_obj_get_x(brightness_hero) == 8 && lv_obj_get_y(brightness_hero) == 28);
    assert(lv_obj_get_width(brightness_hero) == 88 && lv_obj_get_height(brightness_hero) == 77);
    check_brightness_segments(brightness_hero, 1);
    assert(App_Get()->back());
    run(800);

    // Wi-Fi：发出设定后显示 "..."，主控回报一致后结束；主控不回报时 15 s 后放弃等待。
    assert(hal_test::snapshot<dp::WiFi>().available == (PRODUCT_SHUTDOWN_WIFI_BUTTON != 0));
    // 无论能否切换，主控回报的状态都要显示。
    host.wifi.wifi_status = On_Off_Status_ON;
    run(500);
    assert(hal_test::snapshot<dp::WiFi>().on && !hal_test::snapshot<dp::WiFi>().pending);
    host.wifi.wifi_status = On_Off_Status_OFF;
    run(500);
    assert(!hal_test::snapshot<dp::WiFi>().on);
    if (PRODUCT_SHUTDOWN_WIFI_BUTTON) {
        auto& wifi = host.wifi;
        assert(App_Get()->show_page("Pages/SystemDash"));
        run(800);
        choose(i18n::TextId::SystemWifiTitle);
        App_Get()->on_input(App::InputAction::Confirm);
        assert(request.wifi_on == On_Off_Status_ON && request.wifi_pending);
        run(50);
        assert(hal_test::snapshot<dp::WiFi>().pending && find_text(lv_screen_active(), "..."));
        wifi.wifi_status = On_Off_Status_ON;
        run(500);
        assert(!hal_test::snapshot<dp::WiFi>().pending && hal_test::snapshot<dp::WiFi>().on);
        assert(!find_text(lv_screen_active(), "..."));
        App_Get()->on_input(App::InputAction::Confirm);
        assert(request.wifi_on == On_Off_Status_OFF);
        run(14000);
        assert(hal_test::snapshot<dp::WiFi>().pending);
        run(1500);
        assert(!hal_test::snapshot<dp::WiFi>().pending && hal_test::snapshot<dp::WiFi>().on);
        assert(App_Get()->back());
        run(800);
    }

    // 用户关机：SystemDash 电源弹窗（无 Reboot），长按 Power 进度满 100% 确认，短按/提前松开关闭弹窗；
    // SaveConfig 结束时向 HAL 发出一次关机请求。
    assert(App_Get()->show_page("Pages/SystemDash"));
    run(800);
    choose(i18n::TextId::PowerTitle);
    App_Get()->on_input(App::InputAction::Confirm); // 打开电源弹窗，默认焦点 Shutdown
    run(100);
    assert(find_text(App_Get()->focused(), i18n::text(i18n::TextId::ShutdownAction)));
    assert(!find_text(lv_screen_active(), i18n::text(i18n::TextId::RebootAction)));
    // 按键走固件路径：App_Update() 按 HAL::Key_PowerPressed() 电平轮询，弹窗打开时页面接管按下/松开。
    power_key = true;
    run(1000);
    capture_frame(display, argv[1], "power-confirmation-en");
    power_key = false; // 未满 100% 松开：关闭弹窗，不准备关机，也不会被当作单击重新打开
    run(800);
    assert(find_text(App_Get()->focused(), i18n::text(i18n::TextId::PowerTitle)));
    assert(!hal_test::snapshot<dp::Power>().pending);
    App_Get()->on_input(App::InputAction::Confirm);
    run(100);
    power_key = true;
    run(1500);
    assert(on_page("Pages/SystemDash") && !hal_test::snapshot<dp::Power>().pending);
    run(800); // 满 2 s：准备关机并进入 SaveConfig
    assert(on_page("Pages/SaveConfig"));
    assert(hal_test::snapshot<dp::Power>().pending);
    assert(hal_test::snapshot<dp::Power>().action == hal::PowerCommand::Off);
    assert(hal_test::snapshot<dp::Power>().calls == 0);
    power_key = false;
    run(10000);
    assert(hal_test::snapshot<dp::Power>().calls == 1);
    assert(systemInfo.power.ShutdownGoing); // HAL 已开始等待主控确认。
    run(200);
    assert(App_Get()->back() && on_page("Pages/SaveConfig")); // 关机中不能返回
    hal_enter_standby();

    // 主控请求关机：显示原因，不能返回，不再向 HAL 重复请求。
    const int before_resume = power_on_requests;
    power_key = true;
    now += 2500;
    HAL::Power_PowerOffMonitor(); // 只运行 HAL：原始电平按住超过 2 s 仍不得恢复。
    assert(on_page("Pages/Startup") && !systemInfo.power.panel_power_on);
    assert(power_on_requests == before_resume && gpio_read(POWER_CONTROL_PIN) == GPIO_LOW);
    power_key = false;
    run(100);
    hal_power_on_and_boot();
    State::Power().LinuxPowerOff = true;
    run(800);
    assert(on_page("Pages/SaveConfig"));
    assert(find_text(lv_screen_active(), i18n::text(i18n::TextId::SaveConfigPowerOffBoard)));
    assert(App_Get()->back() && on_page("Pages/SaveConfig"));
    run(10000);
    assert(hal_test::snapshot<dp::Power>().calls == 1);
    hal_enter_standby();

    // V1.3 主板没有 MP2762A（GPIO 控制充电），充电初始化步骤不算失败。
    State::Board().online_device.mp2762 = false;
    probe_charger = false;
    std::snprintf(State::Board().hardware_version, sizeof(systemInfo.board.hardware_version), "V1.3");
    hal_power_on_and_boot();
    {
        const auto charger = hal_test::snapshot<dp::Init>().results[2];
        assert(charger.status == DataProc::InitializationStatus::Ok);
        assert(std::strstr(charger.detail.data(), "GPIO charge control (board V1.3)"));
    }

    // 电池过温横幅：仅启用该功能的产品显示。
    State::Power().batteryInfo.Temp_f = 66.0f;
    run(400);
    assert((find_text(lv_layer_top(), "66.0") != nullptr) == (PRODUCT_PAGE_BATTERY_WARNING != 0));
    State::Power().batteryInfo.Temp_f = 30.0f;
    run(400);
    assert(!find_text(lv_layer_top(), "66.0"));

    // SystemLoading 自检非阻塞：I2C 在加载页重新探测；V1.5 主板 MP2762A 不应答判失败；主控不通信最多等 30 s；
    // 失败都不阻止进入首页，等待期间平台关机照常进行。
    /** Request loading through Startup while leaving the host offline for initialization checks. */
    const auto power_on_to_loading = [] {
        power_key = true;
        run(2300);
        power_key = false;
        assert(systemInfo.power.panel_power_on && gpio_read(POWER_CONTROL_PIN) == GPIO_HIGH);
        assert(on_page("Pages/SystemLoading"));
    };
    hal_enter_standby();
    State::Board().online_device.mp2762 = true; // 开机扫描判定 V1.5
    std::snprintf(State::Board().hardware_version, sizeof(systemInfo.board.hardware_version), "V1.5");
    probe_charger = false;
    State::Host().online = false;
    power_on_to_loading();
    run(10000);
    assert(on_page("Pages/SystemLoading")); // 仍在等主控，主循环与界面照常运行
    assert(find_text(lv_screen_active(), i18n::text(i18n::TextId::CheckingHostLink)));
    run(25000); // 第 5 步约在加载开始 2 s 后开始，等满 30 s，再经过完成与就绪页（约 1.5 s）
    assert(on_page("Pages/Dialplate"));
    {
        const auto report = hal_test::snapshot<dp::Init>().results;
        assert(report[1].status == DataProc::InitializationStatus::Ok);
        assert(report[2].status == DataProc::InitializationStatus::Failed);
        assert(std::strstr(report[2].detail.data(), "MP2762A not responding (board V1.5)"));
        assert(report[4].status == DataProc::InitializationStatus::Failed);
        assert(std::strstr(report[4].detail.data(), "no host frame within 30 s"));
    }
    // 主控一通信即继续，不等满 30 s。
    hal_enter_standby();
    probe_charger = true;
    State::Host().online = false;
    power_on_to_loading();
    run(4000);
    assert(on_page("Pages/SystemLoading"));
    State::Host().online = true;
    run(2500);
    assert(on_page("Pages/Dialplate"));
    {
        const auto link = hal_test::snapshot<dp::Init>().results[4];
        assert(link.status == DataProc::InitializationStatus::Ok && std::strstr(link.detail.data(), "host link up"));
    }
    // 等待主控期间强制关机（Function 长按，HAL 置 Force_ShutDown）：立即进入关机页，随后正常待机。
    hal_enter_standby();
    State::Host().online = false;
    power_on_to_loading();
    run(4000);
    assert(on_page("Pages/SystemLoading"));
    function_key = true;
    run(2500);
    assert(shutdown_hint() && !systemInfo.power.Force_ShutDown);
    // 在独立 HAL 采样之前读取满进度，再检查真实 Key_Update 在同一时间戳提交关机。
    now += 4;
    HAL::Key_Update();
    assert(HAL::Key_FunctionHeldMs(now) == HAL::kForcedShutdownHoldMs - 1 && !systemInfo.power.Force_ShutDown);
    ++now;
    App_Update();
    assert(hint_progress(shutdown_hint()) == 100);
    HAL::Key_Update();
    assert(systemInfo.power.Force_ShutDown);
    // 下一次电源监控会立即断电。先只刷新应用，验证关机通知覆盖屏幕上的长按提示。
    run(400, false);
    assert(on_page("Pages/SaveConfig"));
    assert(find_text(lv_screen_active(), i18n::text(i18n::TextId::SaveConfigPowerOffForced)));
    assert(!shutdown_hint());
    hal_enter_standby();
    assert(!shutdown_hint());
    function_key = false;
    run(50);
    function_key = true;
    run(1100);
    assert(on_page("Pages/Startup") && shutdown_hint());
    function_key = false;
    run(5);
    assert(!shutdown_hint());
    State::Host().online = true;

    // 模拟软件复位重建应用：HAL 立即保持主控供电，PowerDevice 无需 Startup 请求即可切到加载页。
    hal_power_on_and_boot(); // 先恢复 Running 电源策略，模拟复位后的静态初值。
    App_Deinit();
    reset_system_info();
    reset_reason = SET;
    const int before_reset = power_on_requests;
    HAL::Power_Init();
    assert(gpio_read(POWER_CONTROL_PIN) == GPIO_HIGH && reset_reason == RESET);
    App_Init();
    HAL::Power_OnCheck();
    assert(systemInfo.power.panel_power_on && !power_key && power_on_requests == before_reset);
    run(300);
    assert(on_page("Pages/SystemLoading"));
    run(7500);
    assert(on_page("Pages/Dialplate") && power_on_requests == before_reset);

    check_shutdown_hint_gestures(display, argv[1]);

    std::printf("%s: DataNode peak %zu (providers %zu, DataBroker capacity %zu)\n", PRODUCT_NAME, peak_nodes,
                provider_count, DataBroker::MaxNodes);
    std::printf("%s: timer peaks service %zu / %zu, LVGL %zu\n", PRODUCT_NAME, peak_service_timers,
                DataTimerManager::kMaxTimers, peak_ui_timers);
    std::printf("%s: LVGL pool peak %lu / %lu bytes (free margin %lu)\n", PRODUCT_NAME,
                static_cast<unsigned long>(peak_used), static_cast<unsigned long>(LV_MEM_SIZE),
                static_cast<unsigned long>(LV_MEM_SIZE - peak_used));
    assert(peak_used + kMinFreeBytes <= LV_MEM_SIZE);

    // 刻意压缩 LVGL 连续余量，验证可选提示退化时 HAL 仍独立触发。
    App_Deinit();
    lv_mem_monitor_t memory;
    lv_mem_monitor(&memory);
    assert(memory.free_biggest_size > 1024);
    void* reservations[128];
    size_t count = 0;
    while (memory.free_biggest_size > 1024) {
        assert(count < sizeof(reservations) / sizeof(reservations[0]));
        // TLSF 按档位向上取整，接近整块的申请可能失败；取一半必定可用，逐步压到 1 KiB 以内。
        reservations[count] = lv_malloc(memory.free_biggest_size / 2);
        assert(reservations[count]);
        ++count;
        lv_mem_monitor(&memory);
    }
    page::ShutdownHint omitted;
    omitted.create(HAL::kForcedShutdownHoldMs);
    assert(!omitted.available());
    assert(!systemInfo.power.Force_ShutDown);
    function_key = true;
    HAL::Key_Update();
    now += HAL::kForcedShutdownHoldMs;
    HAL::Key_Update();
    assert(systemInfo.power.Force_ShutDown);
    while (count)
        lv_free(reservations[--count]);
    return 0;
}
