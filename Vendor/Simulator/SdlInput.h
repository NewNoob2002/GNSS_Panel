#pragma once
#include <SDL.h>

#include "lvgl.h"

class App;

/** SDL 键盘/鼠标到应用操作与 LVGL 指针的映射。 */
class SdlInput {
  public:
    SdlInput() = default;
    ~SdlInput();
    SdlInput(const SdlInput&) = delete;
    SdlInput& operator=(const SdlInput&) = delete;

    /** 在指定显示上创建 LVGL 指针设备；必须先于 display 析构。 */
    bool open(lv_display_t* display);

    /** 处理全部已到达的事件；收到退出请求时返回 false。 */
    bool dispatch(App& app);

  private:
    static void read(lv_indev_t* indev, lv_indev_data_t* data);
    bool on_key_down(App& app, const SDL_KeyboardEvent& event);
    void on_key_up(App& app, SDL_Keycode key);
    void on_mouse_button(App& app, const SDL_MouseButtonEvent& event);
    void on_focus_lost(App& app);

    lv_indev_t* indev_ = nullptr;
    lv_point_t point_{};
    lv_indev_state_t state_ = LV_INDEV_STATE_RELEASED;
    bool enter_down_ = false;
};
