#pragma once
#include "App.h"
#include "Def/DP_Button.h"
#include "ShutdownHint.h"

namespace page {
/** @brief UI 线程的两键路由与 LVGL 控件分发；不持有同步回调参数。 */
class InputRouter {
  public:
    InputRouter(PageManager& manager, lv_group_t* group, DataNode& account)
        : manager_(manager), group_(group), account_(account) {}
    void on_key(App::Key key, bool pressed);
    void on_key_at(App::Key key, bool pressed, uint64_t event_ms);
    void poll_keys(uint64_t now_ms, uint32_t forced_shutdown_elapsed_ms = 0);
    void receive(const dp::ButtonState& state) { sample_ = state; }
    void configure_shutdown_hint(uint16_t hold_ms) { shutdown_hint_.create(hold_ms); }
    void apply_language() { shutdown_hint_.apply_language(); }
    void set_shutdown_state(bool shutting_down, bool entering_standby);
    void cancel_input();
    void cancel_keys();
    /** @brief 平台直接输入保持同步语义，不得从 DataNode 回调中调用。 */
    void on_input(App::InputAction action);
    /** @brief 定时器中消费手势产生的动作，返回本节拍是否已处理。 */
    bool run_pending();
    bool back();
    const char* current_page() const;
    lv_obj_t* focused() const;

  private:
    PageManager& manager_;
    lv_group_t* group_;
    DataNode& account_;
    dp::ButtonState sample_{};
    ShutdownHint shutdown_hint_;
    bool function_pressed_ = false, shutdown_hold_cancelled_ = false, shutting_down_ = false;
    void cancel_shutdown_hint();
    bool power_hold_ = false;
    const char* key_page_ = nullptr;
    App::InputAction pending_action_ = App::InputAction::None;
    /** @brief 上次按键确认的时刻、页面与控件；指针只用于比较，不解引用。 */
    uint64_t confirm_ms_ = 0;
    const char* confirm_page_ = nullptr;
    const lv_obj_t* confirm_focus_ = nullptr;
    lv_obj_t* pressed_ = nullptr;
    const char* pressed_page_ = nullptr;
    /** @brief 有上一级的页面上，Function 单击先暂存，等双击窗口结束才切焦点，使双击只触发返回。 */
    bool next_waiting_ = false;
    uint64_t next_ms_ = 0;
    App::InputAction poll_function(uint64_t now_ms, const dp::ButtonState& sample);
    /** @brief 按住 Power 连发：只在按下时所在的控件上生效，切页、取消或换焦点后须松手重按。 */
    enum class Repeat { Idle, Armed, Repeating, Blocked } repeat_ = Repeat::Idle;
    uint64_t repeat_ms_ = 0;
    const lv_obj_t* repeat_focus_ = nullptr;
    bool poll_repeat(uint64_t now_ms, bool held, bool allowed);
    void dispatch_input(App::InputAction action);
    bool stray_confirm(uint64_t now_ms) const;
};
}
