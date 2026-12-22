#include "InputRouter.h"
#include <cstring>

using namespace page;
using InputAction = App::InputAction;

void InputRouter::on_input(const InputAction action) {
    if (!group_ || manager_.isSwitching())
        return;
    cancel_keys();
    dispatch_input(action);
}

void InputRouter::dispatch_input(const InputAction action) {
    auto* current = manager_.getCurrentPage();
    if (!current)
        return;
    if (action == InputAction::Press && pressed_ == focused() && pressed_page_ == current_page())
        return;
    if (action == InputAction::NextFocus && current->onNextRequest())
        return;
    if (action == InputAction::Confirm && current->onEnterRequest())
        return;
    if (action == InputAction::Commit) {
        current->onCommitRequest();
        return;
    }
    const char* page = current_page();
    if (action == InputAction::Release) {
        lv_obj_t* pressed = pressed_;
        const char* pressed_page = pressed_page_;
        pressed_ = nullptr;
        pressed_page_ = nullptr;
        if (pressed && page && std::strcmp(page, pressed_page) == 0 && lv_obj_is_in_widget_tree(pressed)) {
            lv_obj_set_pressed(pressed, false);
            lv_obj_send_event(pressed, LV_EVENT_RELEASED, nullptr);
            if (lv_group_get_focused(group_) == pressed && !current->onEnterRequest())
                lv_obj_send_event(pressed, LV_EVENT_SHORT_CLICKED, nullptr);
        }
        return;
    }
    if (pressed_ && action != InputAction::None) {
        if (page && std::strcmp(page, pressed_page_) == 0 && lv_obj_is_in_widget_tree(pressed_)) {
            lv_obj_set_pressed(pressed_, false);
            lv_obj_send_event(pressed_, LV_EVENT_PRESS_LOST, nullptr);
        }
        pressed_ = nullptr;
        pressed_page_ = nullptr;
    }
    if (action == InputAction::NextFocus) {
        confirm_page_ = nullptr; // 用户主动换焦点后，紧接着的确认是有意的。
        lv_group_focus_next(group_);
    }
    else if (action == InputAction::PreviousFocus)
        lv_group_focus_prev(group_);
    else if (action == InputAction::Confirm || action == InputAction::Press) {
        if (lv_obj_t* focused = lv_group_get_focused(group_)) {
            if (action == InputAction::Press && page) {
                pressed_ = focused;
                /** @brief 删除通知指向成员；同一控件只保留一份，避免自动重复积累事件。 */
                for (uint32_t i = lv_obj_get_event_count(focused); i > 0; --i) {
                    auto* event = lv_obj_get_event_dsc(focused, i - 1);
                    if (lv_event_dsc_get_user_data(event) == &pressed_)
                        lv_obj_remove_event(focused, i - 1);
                }
                lv_obj_null_on_delete(&pressed_);
                pressed_page_ = page;
                lv_obj_set_pressed(focused, true);
                lv_obj_send_event(focused, LV_EVENT_PRESSED, nullptr);
            } else {
                lv_obj_send_event(focused, LV_EVENT_SHORT_CLICKED, nullptr);
            }
        }
    } else if (action == InputAction::Back) {
        back();
    }
}

void InputRouter::cancel_input() {
    cancel_shutdown_hint();
    if (function_pressed_ && shutdown_hint_.available()) {
        // 实体键仍按着，取消浮层和手势后要等真正松手，避免下一次电平采样被当作新按压。
        (void)dp::Button::notify(account_, {dp::ButtonOperation::Cancel, dp::ButtonKey::Power, false, true});
        (void)dp::Button::notify(account_, {dp::ButtonOperation::Cancel, dp::ButtonKey::Function});
    } else {
        (void)dp::Button::notify(account_, {dp::ButtonOperation::Cancel, dp::ButtonKey::Both, false, true});
    }
    key_page_ = current_page();
    pending_action_ = InputAction::None;
    next_waiting_ = false;
    auto* pressed = pressed_;
    const auto* page = pressed_page_;
    /** @brief 指针按压由 LVGL 持有，单独 reset 不会发出 PRESS_LOST。 */
    if (auto* focus = focused(); focus && lv_obj_is_pressed(focus)) {
        pressed = focus;
        page = current_page();
    }
    pressed_ = nullptr;
    pressed_page_ = nullptr;
    if (pressed && page && current_page() && std::strcmp(page, current_page()) == 0 && lv_obj_is_in_widget_tree(pressed)) {
        lv_obj_set_pressed(pressed, false);
        lv_obj_send_event(pressed, LV_EVENT_PRESS_LOST, nullptr);
    }
}

void InputRouter::cancel_shutdown_hint() {
    shutdown_hint_.hide();
    shutdown_hold_cancelled_ |= function_pressed_;
}

void InputRouter::set_shutdown_state(bool shutting_down, bool entering_standby) {
    shutting_down_ = shutting_down;
    if (shutting_down || entering_standby)
        cancel_shutdown_hint();
}

void InputRouter::cancel_keys() {
    (void)dp::Button::notify(account_, {dp::ButtonOperation::Cancel});
    repeat_ = Repeat::Blocked;
    next_waiting_ = false;
    key_page_ = current_page();
    pending_action_ = InputAction::None;
}

void InputRouter::on_key(App::Key key, bool pressed) {
    if (key == App::Key::Function) {
        function_pressed_ = pressed;
        if (!pressed)
            shutdown_hint_.hide();
    }
    (void)dp::Button::notify(account_, {dp::ButtonOperation::Level,
        key == App::Key::Power ? dp::ButtonKey::Power : dp::ButtonKey::Function, pressed});
}

void InputRouter::on_key_at(App::Key key, bool pressed, uint64_t event_ms) {
    poll_keys(event_ms);
    on_key(key, pressed);
    poll_keys(event_ms);
}

void InputRouter::poll_keys(uint64_t now_ms, uint32_t forced_shutdown_elapsed_ms) {
    // 原始电平可先于 HAL 采到松手。等 HAL 清零再解除取消，避免瞬时松开后重新弹出。
    if (!function_pressed_ && forced_shutdown_elapsed_ms == 0)
        shutdown_hold_cancelled_ = false;
    // 使用平台的实际按住时长，在切页丢弃手势前更新全局提示。
    if (function_pressed_ && !shutdown_hold_cancelled_ && !shutting_down_
        && shutdown_hint_.update(forced_shutdown_elapsed_ms)) {
        next_waiting_ = false;
        if (pending_action_ == InputAction::NextFocus || pending_action_ == InputAction::Back)
            pending_action_ = InputAction::None;
        (void)dp::Button::notify(account_, {dp::ButtonOperation::Cancel, dp::ButtonKey::Function});
    }
    if (manager_.isSwitching() || key_page_ != current_page()) {
        /** @brief 切页时仍推进节点时钟，保持旧时间戳不会重新启动去抖。 */
        cancel_keys();
        (void)dp::Button::notify(account_, {dp::ButtonOperation::Poll, dp::ButtonKey::Both, false, false, now_ms});
        return;
    }
    if (dp::Button::notify(account_, {dp::ButtonOperation::Poll, dp::ButtonKey::Both, false, false, now_ms}) != DataNode::RES_OK)
        return;
    const auto sample = sample_;
    auto* current = manager_.getCurrentPage();
    const bool hold = current && current->wantsPowerHold();
    if (hold != power_hold_) {
        power_hold_ = hold;
        (void)dp::Button::notify(account_, {dp::ButtonOperation::Cancel, dp::ButtonKey::Power});
        return;
    }
    /** @brief 长按确认进行中不接受 Function。 */
    if (hold && pressed_)
        next_waiting_ = false;
    const auto function = hold && pressed_ ? InputAction::None : poll_function(now_ms, sample);
    if (hold) {
        /** @brief 回调已返回后再分发电平；冷启动 Power 已按住时仍须计时。 */
        dispatch_input(sample.power_held ? InputAction::Press : InputAction::Release);
        if (function != InputAction::None && !sample.power_held)
            pending_action_ = function;
        return;
    }
    if (poll_repeat(now_ms, sample.power_held,
                    !sample.function_held && current && current->wantsConfirmRepeat()))
        return;
    if (sample.power != ButtonGesture::Action::None) {
        /** @brief Power 不区分单双击，每次松手都是一次确认。 */
        if (stray_confirm(now_ms))
            return;
        confirm_ms_ = now_ms;
        pending_action_ = InputAction::Confirm;
    } else if (function != InputAction::None)
        pending_action_ = function;
}

App::InputAction InputRouter::poll_function(uint64_t now_ms, const dp::ButtonState& sample) {
    /** @brief 双击窗口 250 ms 加去抖 20 ms：窗口末尾按下的第二击此时必已反映在 function_held 上。 */
    constexpr uint64_t kWaitMs = 270;
    if (sample.function == ButtonGesture::Action::Double) {
        next_waiting_ = false;
        return InputAction::Back;
    }
    if (next_waiting_ && sample.power_held) {
        /** @brief 紧接着按下 Power：先切焦点再处理 Power，确认不能落在旧控件上。 */
        next_waiting_ = false;
        (void)dp::Button::notify(account_, {dp::ButtonOperation::Cancel, dp::ButtonKey::Function});
        dispatch_input(InputAction::NextFocus);
        return InputAction::None;
    }
    if (sample.function == ButtonGesture::Action::Single) {
        if (manager_.getStackDepth() <= 1)
            return InputAction::NextFocus; // 根页面没有返回，不必等待。
        const bool queued = next_waiting_;
        next_waiting_ = true;
        next_ms_ = now_ms;
        return queued ? InputAction::NextFocus : InputAction::None;
    }
    if (next_waiting_ && !sample.function_held && now_ms > next_ms_ + kWaitMs) {
        next_waiting_ = false;
        return InputAction::NextFocus;
    }
    return InputAction::None;
}

/** @brief Function 按下时暂停：确认会清掉它的手势，使换焦点失灵。
 *  @return 本次采样已由连发处理；连发后的松手不再算一次单击。 */
bool InputRouter::poll_repeat(uint64_t now_ms, bool held, bool allowed) {
    constexpr uint64_t kDelayMs = 500, kIntervalMs = 200;
    if (!held) {
        const bool repeated = repeat_ == Repeat::Repeating;
        repeat_ = Repeat::Idle;
        return repeated;
    }
    if (repeat_ == Repeat::Idle) {
        repeat_ = allowed ? Repeat::Armed : Repeat::Blocked;
        repeat_ms_ = now_ms + kDelayMs;
        repeat_focus_ = focused();
    }
    if (repeat_ == Repeat::Blocked)
        return false;
    /** @brief 已连发时即使中途失去资格也保持 Repeating，使松手仍被吞掉。 */
    if (!allowed || focused() != repeat_focus_) {
        if (repeat_ == Repeat::Armed)
            repeat_ = Repeat::Blocked;
        return false;
    }
    if (now_ms < repeat_ms_)
        return false;
    repeat_ = Repeat::Repeating;
    repeat_ms_ = now_ms + kIntervalMs;
    confirm_ms_ = now_ms;
    pending_action_ = InputAction::Confirm;
    return true;
}

bool InputRouter::run_pending() {
    if (pending_action_ == InputAction::None)
        return false;
    const auto action = pending_action_;
    pending_action_ = InputAction::None;
    auto* current = manager_.getCurrentPage();
    if (!group_ || !current || manager_.isSwitching() || key_page_ != current_page())
        return true;
    /** @brief 不经 on_input：其 cancel_keys 会清掉双击窗口，使 Function 第二击无法识别为返回。 */
    if (action == InputAction::Confirm) {
        (void)dp::Button::notify(account_, {dp::ButtonOperation::Cancel, dp::ButtonKey::Function});
        confirm_page_ = current_page();
        confirm_focus_ = focused();
    } else if (action == InputAction::Back && manager_.getStackDepth() <= 1) {
        /** @brief 根页面没有上一级，第二击当作再切一次焦点，连续快按不丢步。 */
        if (!current->onBackRequest())
            dispatch_input(InputAction::NextFocus);
        return true;
    }
    dispatch_input(action);
    return true;
}

/** @brief 习惯性快速双击 Power 时，第一击可能已切页或移走焦点，第二击不能落到新目标上；同一控件连点仍有效。 */
bool InputRouter::stray_confirm(uint64_t now_ms) const {
    constexpr uint64_t kGuardMs = 400;
    return confirm_page_ && now_ms < confirm_ms_ + kGuardMs
           && (confirm_page_ != current_page() || confirm_focus_ != focused());
}

const char* InputRouter::current_page() const {
    auto* current = manager_.getCurrentPage();
    return current ? current->getName() : nullptr;
}

bool InputRouter::back() {
    if (manager_.isSwitching())
        return false;
    cancel_keys();
    if (auto* current = manager_.getCurrentPage(); current && current->onBackRequest())
        return true;
    return manager_.pop() == PageManager::RES_TYPE::OK;
}

lv_obj_t* InputRouter::focused() const {
    return group_ ? lv_group_get_focused(group_) : nullptr;
}
