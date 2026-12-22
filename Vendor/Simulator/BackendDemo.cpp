#include "Backend.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>

#include "App.h"
#include "DemoStatus.h"
#include "Log.h"

namespace {
bool random_status = false;
std::uint32_t random_seed = 1;
std::optional<App> app;

void
print_controls() {
    std::puts("Host controls: arrows/wheel = focus (+1 in editor), Enter/middle click = press/release, "
              "hold 2s to Start, Esc/right click = back/cancel, Ctrl+Enter = commit, Q = quit. "
              "Power/time are simulated.");
    if (random_status) {
        std::printf("Random DEMO status: seed=%u, new battery/charging/Wi-Fi/recording/satellites "
                    "every 3s; publication every 200ms.\n",
                    random_seed);
    }
}
} // namespace

namespace backend {
const char* const kWindowTitle = "App preview";

bool
parse_args(int argc, char** argv) {
    random_status = argc >= 2 && std::strcmp(argv[1], "--random-status") == 0;
    bool valid = argc == 1 || (random_status && argc <= 3);
    if (valid && argc == 3) {
        char* end = nullptr;
        errno = 0;
        const auto value = std::strtoul(argv[2], &end, 10);
        valid = !errno && argv[2][0] >= '0' && argv[2][0] <= '9' && !*end && value <= UINT32_MAX;
        if (valid) {
            random_seed = static_cast<std::uint32_t>(value);
        }
    }
    if (!valid) {
        std::fprintf(stderr, "Usage: %s [--random-status [SEED_0_TO_4294967295]]\n", argv[0]);
    }
    return valid;
}

App*
start() {
    DemoStatus::configure(lv_tick_get, random_status, random_seed);
    app.emplace();
    if (!app->init()) {
        app.reset();
        return nullptr;
    }
    print_controls();
    return &*app;
}

uint32_t
update() {
    app->update();
    return lv_timer_handler();
}

void
stop() {
    app.reset();
}

void
set_power_key(bool) {}

void
on_key(SDL_Keycode) {}
} // namespace backend
