#include "ShutdownHint.h"
#include "Common/PageStyle.h"
#include "I18n.h"
#include "Resource/ResourcePool.h"
#include <algorithm>

namespace page {
namespace {
constexpr uint32_t kHintDelayMs = 1000;
constexpr size_t kSetupFreeBytes = 2U * 1024U;
constexpr int32_t kWidth = 266, kHeight = 60, kInset = 8;
constexpr int32_t kTrackWidth = kWidth - 2 * kInset, kTrackHeight = 4;

void passive(lv_obj_t* obj) {
    lv_obj_remove_style_all(obj);
    lv_obj_set_clickable(obj, false);
    lv_obj_set_scrollable(obj, false);
}
}

ShutdownHint::~ShutdownHint() {
    if (banner_)
        lv_obj_delete(banner_);
}

void ShutdownHint::create(uint16_t hold_ms) {
    if (hold_ms <= kHintDelayMs)
        return;
    // LVGL 对部分对象和样式分配有断言。先确认池能容纳整套控件，再一次性创建。
    lv_mem_monitor_t memory;
    lv_mem_monitor(&memory);
    if (memory.free_biggest_size < kSetupFreeBytes)
        return;
    auto* banner = lv_obj_create(lv_layer_top());
    if (!banner)
        return;
    lv_obj_set_hidden(banner, true);
    auto* label = lv_label_create(banner);
    auto* track = lv_obj_create(banner);
    auto* fill = track ? lv_obj_create(track) : nullptr;
    if (!label || !fill) {
        lv_obj_delete(banner);
        return;
    }

    passive(banner);
    lv_obj_set_size(banner, kWidth, kHeight);
    lv_obj_align(banner, LV_ALIGN_BOTTOM_MID, 0, -10);
    style::panel(banner);
    lv_obj_set_style_border_width(banner, 1, 0);
    lv_obj_set_style_border_color(banner, style::kAccent, 0);

    passive(label);
    lv_obj_set_width(label, kTrackWidth);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 3);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(label, resource_pool::get_font("oswaldBold_18"), 0);
    lv_obj_set_style_text_color(label, style::kText, 0);

    passive(track);
    lv_obj_set_size(track, kTrackWidth, kTrackHeight);
    lv_obj_align(track, LV_ALIGN_BOTTOM_MID, 0, -5);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(track, style::kBorder, 0);

    passive(fill);
    lv_obj_set_size(fill, 0, kTrackHeight);
    lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(fill, style::kAccent, 0);

    hold_ms_ = hold_ms;
    banner_ = banner;
    label_ = label;
    fill_ = fill;
    apply_language();
}

void ShutdownHint::apply_language() {
    if (label_)
        lv_label_set_text_static(label_, i18n::text(i18n::TextId::ForcedShutdownHold));
}

void ShutdownHint::hide() {
    if (banner_ && !lv_obj_is_hidden(banner_))
        lv_obj_set_hidden(banner_, true);
}

bool ShutdownHint::update(uint32_t elapsed_ms) {
    if (!banner_)
        return false;
    if (elapsed_ms < kHintDelayMs) {
        hide();
        return false;
    }
    const auto elapsed = std::min<uint32_t>(elapsed_ms, hold_ms_);
    const auto width = static_cast<int32_t>(kTrackWidth * (elapsed - kHintDelayMs) / (hold_ms_ - kHintDelayMs));
    if (fill_width_ != width) {
        fill_width_ = width;
        lv_obj_set_width(fill_, width);
    }
    const bool was_hidden = lv_obj_is_hidden(banner_);
    if (was_hidden)
        lv_obj_set_hidden(banner_, false);
    return was_hidden;
}
}
