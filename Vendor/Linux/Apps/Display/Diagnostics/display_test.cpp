// 屏幕测试图：颜色条、四角标记与边框，用于确认接线、方向和速率。
#include <cstdio>
#include <cstdlib>

#include "DisplaySession.h"
#include "EventWaiter.h"
#include "Options.h"

using display::EventWaiter;

int
main(int argc, char** argv) {
    display::Options options;
    switch (display::parse_options(argc, argv, display::CommandLine::DisplayOnly, options)) {
        case display::ParseResult::Help: return EXIT_SUCCESS;
        case display::ParseResult::Invalid: return EXIT_FAILURE;
        case display::ParseResult::Ok: break;
    }
    EventWaiter waiter;
    if (!waiter.open()) {
        std::perror("signalfd");
        return EXIT_FAILURE;
    }
    display::DisplaySession session;
    if (!session.open(options)) {
        std::perror(session.error());
        return EXIT_FAILURE;
    }
    lv_display_pattern();

    auto event = EventWaiter::Event::Timeout;
    while (event == EventWaiter::Event::Timeout) {
        const int wait_ms = session.update();
        if (wait_ms < 0) {
            std::perror(session.error());
            return EXIT_FAILURE;
        }
        event = waiter.wait(-1, wait_ms);
    }
    if (event == EventWaiter::Event::Error) {
        std::perror("event wait");
        return EXIT_FAILURE;
    }
    if (!session.close()) {
        std::perror(session.error());
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
