// 单独运行的前面板程序：显示演示数据，用于检查屏幕、按键与页面。与 Survey 内的面板线程共用 PanelLoop。
#include <cerrno>
#include <cstdlib>
#include <cstring>

#include "EventWaiter.h"
#include "HostLog.h"
#include "Log.h"
#include "Options.h"
#include "PanelLoop.h"

int
main(int argc, char** argv) {
    host_log_init();
    display::Options options;
    switch (display::parse_options(argc, argv, display::CommandLine::App, options)) {
        case display::ParseResult::Help: return EXIT_SUCCESS;
        case display::ParseResult::Invalid: return EXIT_FAILURE;
        case display::ParseResult::Ok: break;
    }

    display::EventWaiter waiter;
    if (!waiter.open()) {
        APP_LOG_E("Linux", "signalfd: %s", std::strerror(errno));
        return EXIT_FAILURE;
    }
    return panel::run_panel(options, waiter, nullptr) ? EXIT_SUCCESS : EXIT_FAILURE;
}
