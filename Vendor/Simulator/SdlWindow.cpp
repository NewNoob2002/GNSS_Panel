#include "SdlWindow.h"

#include "Log.h"
#include "Utils/lv_ext/LvglLog.h"

namespace {
constexpr uint32_t kFadeMs = 300;
constexpr uint32_t kFadeStepMs = 16;
} // namespace

SdlWindow::~SdlWindow() {
    if (display_) {
        lv_display_delete(display_);
    }
    if (texture_) {
        SDL_DestroyTexture(texture_);
    }
    if (renderer_) {
        SDL_DestroyRenderer(renderer_);
    }
    if (window_) {
        SDL_DestroyWindow(window_);
    }
    SDL_Quit(); // 未初始化或初始化失败时调用也安全
}

bool
SdlWindow::open(const char* title) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        APP_LOG_E("Sim", "SDL init: %s", SDL_GetError());
        return false;
    }
    window_ =
        SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kWidth, kHeight, SDL_WINDOW_SHOWN);
    renderer_ = window_ ? SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE) : nullptr;
    texture_ =
        renderer_ ? SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kWidth, kHeight)
                  : nullptr;
    if (!texture_) {
        APP_LOG_E("Sim", "SDL window: %s", SDL_GetError());
        return false;
    }

    lv_init();
    app_lvgl_log_init();
    APP_LOG_I("Sim", "SDL and LVGL initialized");
    lv_tick_set_cb(SDL_GetTicks);
    display_ = lv_display_create(kWidth, kHeight);
    if (!display_) {
        APP_LOG_E("Sim", "LVGL display init failed");
        return false;
    }
    lv_display_set_color_format(display_, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display_, draw_buffer_.data(), nullptr, sizeof(draw_buffer_),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display_, flush);
    lv_display_set_user_data(display_, this);
    return true;
}

void
SdlWindow::flush(lv_display_t* display, const lv_area_t* area, uint8_t* px_map) {
    const auto* colors = reinterpret_cast<const uint16_t*>(px_map);
    auto* self = static_cast<SdlWindow*>(lv_display_get_user_data(display));
    for (int y = area->y1; y <= area->y2; ++y) {
        for (int x = area->x1; x <= area->x2; ++x) {
            const uint16_t pixel = *colors++;
            const uint32_t red = ((pixel >> 11) & 31) * 255 / 31;
            const uint32_t green = ((pixel >> 5) & 63) * 255 / 63;
            const uint32_t blue = (pixel & 31) * 255 / 31;
            self->pixels_[y * kWidth + x] = 0xff000000u | (red << 16) | (green << 8) | blue;
        }
    }
    self->dirty_ = true;
    lv_display_flush_ready(display);
}

void
SdlWindow::set_title(const char* title) {
    SDL_SetWindowTitle(window_, title);
}

bool
SdlWindow::present(uint8_t brightness) {
    const uint32_t now = SDL_GetTicks();
    if (!fade_started_ && dirty_) {
        // lv_timer_handler 已完成首帧的全部 flush，再以黑色首帧开始渐亮。
        fade_started_ms_ = fade_step_ms_ = now;
        fade_started_ = true;
    }
    const bool fade_step = fade_started_ && !fade_done_ && now - fade_step_ms_ >= kFadeStepMs;
    if (!dirty_ && !fade_step && !(fade_done_ && shown_brightness_ != brightness)) {
        return true;
    }

    const uint32_t elapsed = now - fade_started_ms_;
    fade_done_ = fade_done_ || elapsed >= kFadeMs;
    const uint8_t level =
        fade_done_ ? brightness
                   : static_cast<uint8_t>(brightness * elapsed * (2U * kFadeMs - elapsed) / (kFadeMs * kFadeMs));
    fade_step_ms_ = now;
    if (SDL_SetTextureColorMod(texture_, level, level, level) != 0
        || SDL_UpdateTexture(texture_, nullptr, pixels_.data(), kWidth * static_cast<int>(sizeof(pixels_[0]))) != 0
        || SDL_RenderClear(renderer_) != 0 || SDL_RenderCopy(renderer_, texture_, nullptr, nullptr) != 0) {
        APP_LOG_E("Sim", "SDL render: %s", SDL_GetError());
        return false;
    }
    SDL_RenderPresent(renderer_);
    shown_brightness_ = level;
    dirty_ = false;
    return true;
}
