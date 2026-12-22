#pragma once
#include "Options.h"
#include "linux_display.h"
#include "lv_display.h"

namespace display {

/**
 * 从 spidev 到 LVGL 显示的完整会话，析构时按相反顺序释放。
 * 失败的调用设置 errno，error() 给出失败的步骤。LVGL 只能在创建会话的线程使用；
 * 依赖 LVGL 对象的应用必须先于会话销毁。
 */
class DisplaySession {
  public:
    DisplaySession() = default;
    ~DisplaySession();
    DisplaySession(const DisplaySession&) = delete;
    DisplaySession& operator=(const DisplaySession&) = delete;

    /** after_lv_init 在 lv_init() 之后、创建显示之前调用，用于接管 LVGL 日志。 */
    bool open(const Options& options, void (*after_lv_init)() = nullptr);

    /** 运行到期的 LVGL 定时器并推送画面，返回下一轮的等待毫秒数；推送失败返回 -1。 */
    int update();

    /** 释放显示并关闭设备；重复调用无副作用。 */
    bool close();

    const char*
    error() const {
        return error_;
    }

    lv_display_t*
    handle() const {
        return port_.display;
    }

  private:
    bool fail(const char* step);

    linux_display io_{-1, -1, -1, 0};
    Rm690a0 screen_{};
    panel_display port_{};
    const char* error_ = "";
};

} // namespace display
