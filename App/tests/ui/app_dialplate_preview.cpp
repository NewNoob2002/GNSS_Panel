#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "UI/Dialplate/DialplateView.h"
#include "lvgl_private.h"
#include "UI/Resource/ResourcePool.h"
#include "UI/Common/BatteryStyle.h"
#include "UI/Common/PageStyle.h"

static double
channel_luminance(uint8_t value) {
    const double srgb = static_cast<double>(value) / 255.0;
    return srgb <= 0.04045 ? srgb / 12.92 : std::pow((srgb + 0.055) / 1.055, 2.4);
}

static double
contrast_ratio(lv_color_t a, lv_color_t b) {
    const auto lum = [](lv_color_t c) {
        return 0.2126 * channel_luminance(c.red) + 0.7152 * channel_luminance(c.green)
               + 0.0722 * channel_luminance(c.blue);
    };
    const double l1 = lum(a), l2 = lum(b);
    return (std::max(l1, l2) + 0.05) / (std::min(l1, l2) + 0.05);
}

/** @brief 通过公开 API 读取对象的屏幕绝对坐标供布局断言使用。 */
static lv_area_t
object_coords(const lv_obj_t* object) {
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    return area;
}

constexpr int width_px = 294;
constexpr int height_px = 126;
static uint16_t frame_pixels[width_px * height_px];
static uint16_t draw_pixels[width_px * 20];
static unsigned flush_count;

static void advance(unsigned ms) {
    for (unsigned elapsed = 0; elapsed < ms; elapsed += 10) {
        lv_tick_inc(10);
        lv_timer_handler();
    }
}

static void
flush(lv_display_t* driver, const lv_area_t* area, uint8_t* px_map) {
    uint16_t* pixels = (uint16_t*)px_map;
    assert(area->x1 >= 0 && area->y1 >= 0 && area->x2 < width_px && area->y2 < height_px);
    const int row_width_px = area->x2 - area->x1 + 1;
    for (int y = area->y1; y <= area->y2; ++y)
        std::memcpy(&frame_pixels[y * width_px + area->x1], &pixels[(y - area->y1) * row_width_px],
                    (std::size_t)row_width_px * sizeof(uint16_t));
    ++flush_count;
    lv_display_flush_ready(driver);
}

static bool save_ppm(const char* path) {
    FILE* file = std::fopen(path, "wb");
    if (!file)
        return false;
    bool ok = std::fprintf(file, "P6\n%d %d\n255\n", width_px, height_px) > 0;
    for (const uint16_t color : frame_pixels) {
        const uint8_t rgb[] = {(uint8_t)(((color >> 11) & 31) * 255 / 31), (uint8_t)(((color >> 5) & 63) * 255 / 63),
                               (uint8_t)((color & 31) * 255 / 31)};
        if (ok && std::fwrite(rgb, 1, sizeof(rgb), file) != sizeof(rgb))
            ok = false;
    }
    return std::fclose(file) == 0 && ok;
}

int main(int argc, char** argv) {
    if (argc > 2)
        return 2;
    lv_init();
    lv_display_t* display = lv_display_create(width_px, height_px);
    assert(display);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, draw_pixels, NULL, sizeof(draw_pixels), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    assert(display);

    resource_pool::init();
    assert(resource_pool::get_image("ui_settings") && resource_pool::get_image("ui_satellite"));
    assert(!resource_pool::get_image("settings")); // 旧位图已由生成的 ui_* 图标替代并移除。
    assert(resource_pool::get_font("oswaldBold_30") && resource_pool::get_font("oswaldBold_12"));
    page::DialplateView view{};
    view.create(lv_screen_active());
    assert(view.widgets().top_info.cont && view.widgets().btn_cont.btn_map && view.widgets().btn_cont.btn_rec);
    view.appear_anim_start();
    advance(600);
    const std::array names{"ui_work", "ui_record", "ui_info", "ui_settings"};
    const std::array buttons{view.widgets().btn_cont.btn_map, view.widgets().btn_cont.btn_rec,
                             view.widgets().btn_cont.btn_menu, view.widgets().btn_cont.btn_shutdown};
    assert(lv_obj_get_child_count(lv_screen_active()) == 2); // 首页没有焦点文字说明。
    for (unsigned i = 0; i < buttons.size(); ++i) {
        const auto* image = static_cast<const lv_image_dsc_t*>(resource_pool::get_image(names[i]));
        assert(image && image->header.w == 16 && image->header.h == 16);
        assert(image->header.cf == LV_COLOR_FORMAT_A8 && image->data_size == 256);
        unsigned peak = 0;
        for (unsigned pixel = 0; pixel < image->data_size; ++pixel)
            if (image->data[pixel] > peak)
                peak = image->data[pixel];
        assert(peak == 255);
        assert(lv_obj_get_style_bg_image_src(buttons[i], LV_PART_MAIN) == image);
        assert(lv_color_to_u32(lv_obj_get_style_bg_image_recolor(buttons[i], LV_PART_MAIN))
               == lv_color_to_u32(lv_color_white()));
        assert(lv_obj_get_style_bg_image_recolor_opa(buttons[i], LV_PART_MAIN) == LV_OPA_COVER);
        assert(lv_obj_get_width(buttons[i]) == 56 && lv_obj_get_height(buttons[i]) == 32);
    }
    const auto controls = view.controls(true);
    auto* group = lv_group_create();
    assert(group);
    for (auto* control : controls)
        lv_group_add_obj(group, control);
    advance(250);
    // 滚轮可在一帧内连续切换；旧焦点的橙框必须立即消失。
    for (unsigned step = 0; step < 100; ++step) {
        if (step % 3 == 0)
            lv_group_focus_prev(group);
        else
            lv_group_focus_next(group);
        advance(step % 4 * 10);
        auto* focused = lv_group_get_focused(group);
        for (auto* control : controls) {
            const bool selected = control == focused;
            assert(lv_obj_is_focused(control) == selected);
            assert((lv_color_to_u32(lv_obj_get_style_border_color(control, LV_PART_MAIN))
                    == lv_color_to_u32(page::style::kAccent))
                   == selected);
            assert(lv_obj_get_style_border_width(control, LV_PART_MAIN) == (selected ? 2 : 1));
        }
    }
    lv_group_delete(group);
    const auto& top = view.widgets().top_info;
    assert(std::strcmp(lv_label_get_text(top.satellite_label), "--/--") == 0);
    page::DialplateState device{};
    device.satellites_valid = true;
    const struct {
        unsigned used, tracked;
    } counts[] = {{0, 0}, {9, 14}, {18, 26}, {10, 100}, {999, 999}};
    for (const auto& count : counts) {
        device.satellites_used = count.used;
        device.satellites_tracked = count.tracked;
        view.update(device);
        lv_obj_update_layout(top.cont);
        char expected[24];
        std::snprintf(expected, sizeof(expected), "%u/%u", count.used, count.tracked);
        assert(std::strcmp(lv_label_get_text(top.satellite_label), expected) == 0);
        const auto card = object_coords(top.icon_satellite), text = object_coords(top.satellite_label);
        assert(text.x1 > card.x1 && text.x2 < card.x2 && text.y2 < card.y2);
        assert(card.x2 < object_coords(top.radio_card).x1);
    }
    // 小号红字对卡片底对比度须满足 WCAG AA (>= 4.5:1)，控件边框对卡片底 >= 3.0:1，低电与小号危险红共用同一常量。
    assert(contrast_ratio(page::style::kDangerText, page::style::kCard) >= 4.5);
    assert(contrast_ratio(page::style::kBorder, page::style::kCard) >= 3.0);
    assert(lv_color_to_u32(page::battery::kLow) == lv_color_to_u32(page::style::kDangerText));
    // 定位状态：两种语言下文案不越界、字形齐全，颜色与段数对应，基准站和演示不显示质量条。
    const struct {
        hal::FixStatus fix;
        hal::WorkMode mode;
        bool simulated;
        lv_color_t color;
        int level;
    } looks[] = {{hal::FixStatus::None, hal::WorkMode::Rover, false, page::style::kDangerText, 0},
                 {hal::FixStatus::Single, hal::WorkMode::Rover, false, page::style::kHighlight, 1},
                 {hal::FixStatus::Float, hal::WorkMode::Rover, false, page::style::kHighlight, 2},
                 {hal::FixStatus::Fixed, hal::WorkMode::Rover, false, page::style::kSuccess, 3},
                 {hal::FixStatus::Fixed, hal::WorkMode::Base, false, page::style::kInfo, -1},
                 {hal::FixStatus::Fixed, hal::WorkMode::Rover, true, page::style::kDangerText, -1}};
    for (auto language : {i18n::Language::Russian, i18n::Language::English}) {
        i18n::set_language(language);
        for (const auto& look : looks) {
            device.fix = look.fix;
            device.work_mode = look.mode;
            device.simulated = look.simulated;
            view.update(device);
            lv_obj_update_layout(top.cont);
            const char* text = lv_label_get_text(top.position_label);
            const auto* font = lv_obj_get_style_text_font(top.position_label, LV_PART_MAIN);
            for (uint32_t i = 0; text[i];) {
                lv_font_glyph_dsc_t glyph{};
                assert(lv_font_get_glyph_dsc(font, &glyph, lv_text_encoded_next(text, &i), 0) && !glyph.is_placeholder);
            }
            lv_point_t size;
            lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            assert(size.x > 0 && size.x <= lv_obj_get_width(top.position_label));
            assert(object_coords(top.position_label).x2 < object_coords(top.icon_satellite).x1);
            assert(lv_color_to_u32(lv_obj_get_style_text_color(top.position_label, LV_PART_MAIN))
                   == lv_color_to_u32(look.color));
            for (int i = 0; i < 3; ++i) {
                auto* bar = top.position_bars[i];
                assert(lv_obj_is_hidden(bar) == (look.level < 0));
                assert(object_coords(bar).y2 < object_coords(top.cont).y2);
                assert(look.level < 0
                       || lv_color_to_u32(lv_obj_get_style_bg_color(bar, LV_PART_MAIN))
                              == lv_color_to_u32(i < look.level ? look.color : page::style::kTrack));
            }
        }
    }
    device = {};
    view.update(device);
    assert(std::strcmp(lv_label_get_text(top.satellite_label), "--/--") == 0);
    device.satellites_valid = true;
    device.satellites_used = 18;
    device.satellites_tracked = 26;
    device.work_valid = true;
    device.work_mode = hal::WorkMode::Base;
    device.radio_on = true;
    view.update(device);
    assert(std::strcmp(lv_label_get_text(top.mode_label), "BASE") == 0);
    assert(std::strcmp(lv_label_get_text(top.radio_label), "TX") == 0);
    assert(lv_color_to_u32(lv_obj_get_style_text_color(top.mode_label, LV_PART_MAIN))
           == lv_color_to_u32(page::style::kInfo));
    device.radio_on = false;
    view.update(device);
    assert(std::strcmp(lv_label_get_text(top.radio_label), "OFF") == 0);
    device.work_valid = false;
    view.update(device);
    assert(std::strcmp(lv_label_get_text(top.mode_label), "--") == 0);
    assert(std::strcmp(lv_label_get_text(top.radio_label), "--") == 0);
    device.work_valid = true;
    device.work_mode = hal::WorkMode::Rover;
    device.radio_on = true;
    view.update(device);
    assert(std::strcmp(lv_label_get_text(top.mode_label), "ROVER") == 0);
    assert(std::strcmp(lv_label_get_text(top.radio_label), "RX") == 0);
    assert(lv_color_to_u32(lv_obj_get_style_text_color(top.mode_label, LV_PART_MAIN))
           == lv_color_to_u32(page::style::kSuccess));
    advance(400);
    assert(std::strcmp(lv_label_get_text(top.satellite_label), "18/26") == 0);
    lv_refr_now(display);
    assert(flush_count && lv_obj_get_child_count(lv_screen_active()) >= 2);
    unsigned nonblack_pixels = 0;
    for (const uint16_t color : frame_pixels) {
        nonblack_pixels += ((color >> 11) & 31) || ((color >> 5) & 63) || (color & 31);
    }
    assert(nonblack_pixels > 100);

    device.record_valid = true;
    for (bool recording : {true, false}) {
        device.recording = recording;
        view.update(device);
        assert(lv_obj_get_style_bg_image_src(view.widgets().btn_cont.btn_rec, LV_PART_MAIN)
               == resource_pool::get_image("ui_record"));
        assert(lv_color_to_u32(lv_obj_get_style_border_color(view.widgets().btn_cont.btn_rec, LV_PART_MAIN))
               == (lv_color_to_u32(recording ? page::style::kDanger : page::style::kBorder)));
    }
    const bool saved = argc == 1 || save_ppm(argv[1]);
    view.destroy();
    lv_obj_clean(lv_screen_active());
    if (!saved) {
        std::perror("save preview");
        return 1;
    }
    return 0;
}
