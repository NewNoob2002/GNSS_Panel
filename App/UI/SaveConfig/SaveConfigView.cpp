#include "SaveConfigView.h"
#include "UI/Common/SettingsStyle.h"

using namespace page;
using i18n::TextId;

void SaveConfigView::create(lv_obj_t* root) {
    const auto* small = resource_pool::get_font("oswaldBold_12");
    const auto* large = resource_pool::get_font("oswaldBold_18");
    ring_ = style::ring(root, 14, 34, 84, 5, style::kDanger);
    lv_arc_set_range(ring_, 0, 1000);
    icon_ = settings_style::icon(ring_, "ui_power", 34, 14, style::kDangerText);
    seconds_ = style::label(ring_, resource_pool::get_font("rajdhaniBold_40"), 10, 40, 64);
    lv_obj_set_style_text_align(seconds_, LV_TEXT_ALIGN_CENTER, 0);
    shutdown_icon_ = settings_style::icon(ring_, "ui_power_large", 26, 26, style::kDangerText);
    settings_style::set_visible(shutdown_icon_, false);
    lv_obj_set_user_data(ring_, this);
    set_progress(ring_, 0);

    column_ = style::box(root, 114, 28, 174, 96);
    lv_obj_set_flex_flow(column_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(column_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(column_, 2, 0);
    action_ = style::label(column_, small, 0, 0, 174);
    headline_ = style::label(column_, large, 0, 0, 174);
    lv_obj_set_style_text_line_space(headline_, -4, 0);
    subtitle_ = style::label(column_, small, 0, 0, 174);
    lv_obj_set_style_text_color(subtitle_, style::kMuted, 0);
    lv_obj_set_style_pad_top(subtitle_, 2, 0);

    lv_anim_init(&progress_animation_);
    lv_anim_set_var(&progress_animation_, ring_);
    lv_anim_set_exec_cb(&progress_animation_, set_progress);
    lv_anim_set_values(&progress_animation_, 0, 1000);
    lv_anim_set_duration(&progress_animation_, 8000);
    lv_anim_set_path_cb(&progress_animation_, lv_anim_path_linear);
}

void SaveConfigView::stop() const {
    lv_anim_delete(ring_, set_progress);
    lv_anim_delete(ring_, rotate_spinner);
    for (auto* obj : {ring_, column_})
        lv_anim_delete(obj, settings_style::move_in);
}

void SaveConfigView::destroy() {
    unbind();
    stop();
}

bool SaveConfigView::bind(lv_subject_t* subject) {
    unbind();
    observer_ = lv_subject_add_observer(subject, on_state, this);
    return observer_ != nullptr;
}

void SaveConfigView::unbind() {
    if (observer_) {
        lv_observer_delete(observer_);
        observer_ = nullptr;
    }
}

void SaveConfigView::on_state(lv_observer_t* observer, lv_subject_t* subject) {
    auto* self = static_cast<SaveConfigView*>(lv_observer_get_user_data(observer));
    self->update(*static_cast<const SaveConfigState*>(lv_subject_get_pointer(subject)));
}

void SaveConfigView::appear() {
    stop();
    shutting_down_ = false;
    lv_arc_set_rotation(ring_, 270);
    lv_arc_set_angles(ring_, 0, 0);
    set_progress(ring_, 0);
    settings_style::set_visible(icon_, true);
    settings_style::set_visible(seconds_, true);
    settings_style::set_visible(shutdown_icon_, false);
    settings_style::reveal(ring_);
    settings_style::reveal(column_, 40);
}

void SaveConfigView::update(const SaveConfigState& state) {
    if (state.shutting_down && !shutting_down_) {
        shutting_down_ = true;
        lv_anim_delete(ring_, set_progress);
        lv_arc_set_angles(ring_, 0, 90);
        settings_style::set_visible(icon_, false);
        settings_style::set_visible(seconds_, false);
        settings_style::set_visible(shutdown_icon_, true);
        lv_anim_t animation;
        lv_anim_init(&animation);
        lv_anim_set_var(&animation, ring_);
        lv_anim_set_exec_cb(&animation, rotate_spinner);
        lv_anim_set_values(&animation, 270, 630);
        lv_anim_set_duration(&animation, 1200);
        lv_anim_set_path_cb(&animation, lv_anim_path_linear);
        lv_anim_set_repeat_count(&animation, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&animation);
    }
    const bool restart = !shutting_down_ && state.power_action == hal::PowerCommand::Reboot;
    const auto color = restart ? style::kAccent : style::kDanger;
    if (lv_color_to_u32(lv_obj_get_style_arc_color(ring_, LV_PART_INDICATOR)) != lv_color_to_u32(color))
        lv_obj_set_style_arc_color(ring_, color, LV_PART_INDICATOR);
    const auto action_color = restart ? style::kAccent : style::kDangerText;
    settings_style::set_recolor(icon_, action_color);
    settings_style::set_text_color(action_, action_color);
    settings_style::set_text(action_,
                             i18n::text(restart ? TextId::SaveConfigRestarting : TextId::SaveConfigPoweringOff));
    auto headline = TextId::SaveConfigWarning;
    if (shutting_down_) {
        headline = state.power_cause == hal::PowerCause::Host         ? TextId::SaveConfigPowerOffBoard
                   : state.power_cause == hal::PowerCause::LowBattery ? TextId::SaveConfigPowerOffLowBattery
                   : state.power_cause == hal::PowerCause::User       ? TextId::SaveConfigPowerOffPushKey
                                                                       : TextId::SaveConfigPowerOffForced;
    }
    const bool rejected = state.reply_rejected && !state.reply_pending && !state.power_pending && !shutting_down_;
    if (rejected)
        headline = TextId::RequestRejected;
    settings_style::set_text(headline_, i18n::text(headline));
    settings_style::set_visible(subtitle_, !rejected); // 未关机，不再提示保持供电
    settings_style::set_text(subtitle_,
                             i18n::text(state.power_pending && !shutting_down_ ? TextId::SaveConfigCancelHint
                                                                               : TextId::SaveConfigKeepPower));
}

void SaveConfigView::set_progress(void* obj, int32_t progress) {
    auto* view = static_cast<SaveConfigView*>(lv_obj_get_user_data(static_cast<lv_obj_t*>(obj)));
    progress = progress < 0 ? 0 : progress > 1000 ? 1000 : progress;
    if (lv_arc_get_value(view->ring_) != progress)
        lv_arc_set_value(view->ring_, static_cast<int16_t>(progress));
    const auto seconds = ((1000 - progress) * 8 + 999) / 1000;
    char text[2];
    lv_snprintf(text, sizeof(text), "%ld", static_cast<long>(seconds));
    settings_style::set_text(view->seconds_, text);
}

void SaveConfigView::rotate_spinner(void* obj, int32_t angle) {
    lv_arc_set_rotation(static_cast<lv_obj_t*>(obj), static_cast<uint16_t>(angle % 360));
}
