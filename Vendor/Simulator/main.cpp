// 统一 PC SDL 模拟器入口：共享应用（App/）+ CMake 选择的后端（Backend.h）。窗口 294×126，1:1 像素。
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>

#include "App.h"
#include "Backend.h"
#include "DataProc.h"
#include "Def/DP_Settings.h"
#include "HAL/Def/HAL_Board.h"
#include "HostLog.h"
#include "Log.h"
#include "SdlInput.h"
#include "SdlWindow.h"

namespace {
constexpr uint32_t kMaxWaitMs = 5; // 业务轮询的最长间隔，与 HC32 主循环量级一致
volatile std::sig_atomic_t stop_requested = 0;

void
on_signal(int) {
    stop_requested = 1;
}

/** 设置页选择的亮度；读取失败时保持 previous。 */
uint8_t
panel_brightness(uint8_t previous) {
    dp::Settings::State settings;
    return dp::Settings::pull(*DataProc::Broker()->mainNode(), settings) == DataNode::RES_OK
               ? hal::brightness_panel_value(settings.brightness)
               : previous;
}

bool
run(App& app, SdlWindow& window, SdlInput& input) {
    uint8_t brightness = 255;
    while (!stop_requested) {
        if (!input.dispatch(app)) {
            stop_requested = 1;
        }
        const uint32_t next = backend::update();
        window.set_title(app.current_page());
        brightness = panel_brightness(brightness);
        if (!window.present(brightness)) {
            return false;
        }
        // 事件留在队列中，由下一轮 dispatch() 处理。
        SDL_WaitEventTimeout(nullptr, static_cast<int>(std::clamp<uint32_t>(next, 1, kMaxWaitMs)));
    }
    return true;
}
} // namespace

int
main(int argc, char** argv) {
    host_log_init();
    if (!backend::parse_args(argc, argv)) {
        return EXIT_FAILURE;
    }
    if (std::signal(SIGINT, on_signal) == SIG_ERR || std::signal(SIGTERM, on_signal) == SIG_ERR) {
        APP_LOG_E("Sim", "signal: %s", std::strerror(errno));
        return EXIT_FAILURE;
    }

    // 析构顺序与声明相反：先指针设备，再显示与窗口。
    SdlWindow window;
    SdlInput input;
    if (!window.open(backend::kWindowTitle) || !input.open(window.display())) {
        return EXIT_FAILURE;
    }
    App* app = backend::start();
    if (!app) {
        APP_LOG_E("Sim", "App init failed");
        return EXIT_FAILURE;
    }
    const bool ok = run(*app, window, input);
    backend::stop();
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
