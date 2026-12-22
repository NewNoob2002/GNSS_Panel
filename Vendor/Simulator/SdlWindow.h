#pragma once
#include <SDL.h>
#include <array>
#include <cstdint>

#include "lvgl.h"

/** 294×126 的 SDL 窗口与对应的 LVGL 显示；析构时按相反顺序释放。 */
class SdlWindow {
  public:
    SdlWindow() = default;
    ~SdlWindow();
    SdlWindow(const SdlWindow&) = delete;
    SdlWindow& operator=(const SdlWindow&) = delete;

    /** 初始化 SDL 与 LVGL 并创建窗口；失败时记录日志并返回 false。 */
    bool open(const char* title);

    /** 有新画面或亮度变化时提交窗口；首帧从黑色渐亮到 brightness。SDL 出错返回 false。 */
    bool present(uint8_t brightness);

    void set_title(const char* title);

    lv_display_t*
    display() const {
        return display_;
    }

  private:
    static constexpr int kWidth = 294;
    static constexpr int kHeight = 126;

    static void flush(lv_display_t* display, const lv_area_t* area, uint8_t* px_map);

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* texture_ = nullptr;
    lv_display_t* display_ = nullptr;
    std::array<uint16_t, kWidth * 20> draw_buffer_{};
    std::array<uint32_t, kWidth * kHeight> pixels_{};
    bool dirty_ = false;

    uint32_t fade_started_ms_ = 0;
    uint32_t fade_step_ms_ = 0;
    bool fade_started_ = false;
    bool fade_done_ = false;
    uint8_t shown_brightness_ = 0;
};
