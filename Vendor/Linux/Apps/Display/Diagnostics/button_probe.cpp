// 单独测按键，避免屏幕同步 SPI flush 阻塞采样；与 display_app 使用同一种 --input 写法。
#include <cstdio>
#include <cstdlib>

#include "EventWaiter.h"
#include "KeyInput.h"

using display::EventWaiter;
using display::KeyInput;

int
main(int argc, char** argv) {
    display::KeyConfig config;
    if (argc != 2 || !display::parse_key_config(argv[1], config) || config.source == display::KeyConfig::Source::None) {
        std::fprintf(stderr, "用法: %s /dev/input/eventN | gpio:POWER,FUNCTION[,high|low] | sysfs:NUMBER,FUNCTION[,high|low]\n", argv[0]);
        return 2;
    }
    EventWaiter waiter;
    KeyInput keys;
    if (!waiter.open() || !keys.open(config)) {
        if (const char* detail = keys.open_error()) {
            std::fprintf(stderr, "%s: %s\n", config.spec, detail);
        } else {
            std::perror(config.spec);
        }
        return EXIT_FAILURE;
    }
    const int wait_ms = config.source == display::KeyConfig::Source::Sysfs ? KeyInput::kSysfsPollMs : -1;
    for (;;) {
        display::KeyEvent event;
        KeyInput::Result result;
        while ((result = keys.read(event)) == KeyInput::Result::Event) {
            std::printf("%llu ms  %s %s\n", static_cast<unsigned long long>(event.time_ms),
                        event.key == display::KeyEvent::Key::Power ? "Power" : "Function",
                        event.pressed ? "press" : "release");
            std::fflush(stdout);
        }
        if (result == KeyInput::Result::Error) {
            std::perror("key read");
            return EXIT_FAILURE;
        }
        switch (waiter.wait(keys.fd(), wait_ms)) {
            case EventWaiter::Event::Stop: return EXIT_SUCCESS;
            case EventWaiter::Event::Error: std::perror("event wait"); return EXIT_FAILURE;
            default: break;
        }
    }
}
