#pragma once
#include "BrightnessFade.h"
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

    /** 设置原始面板亮度（0..255）。首帧前或息屏中仅记录目标值，渐亮中或完成后立即生效。 */
    bool set_brightness(uint8_t level);

    /** 息屏：先将亮度置 0 再进入睡眠；期间 LVGL 照常运行但不访问 SPI。重复调用无副作用。 */
    bool sleep();

    /** 唤醒：退出睡眠并使整屏失效，待下一完整帧完成后渐亮恢复。重复调用无副作用。 */
    bool wake();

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
    BrightnessFade fade_{};
    const char* error_ = "";
};

} // namespace display
