// 实屏运行 LVGL 官方 benchmark，跑完全部场景后输出实际帧率并退出。
#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "DisplaySession.h"
#include "EventWaiter.h"
#include "Options.h"
#include "benchmark/lv_demo_benchmark.h"
#include "demo_perf.h"
#include "lv_tick_posix.h"

using display::EventWaiter;

namespace {
constexpr uint32_t kReportMs = 5000;
bool finished = false;

/** 上游汇总取自 LV_USE_PERF_MONITOR，本配置关闭它以免影响测量，汇总恒为 0；只用回调得知结束。 */
void
on_benchmark_end(const lv_demo_benchmark_summary_t*) {
    finished = true;
}

/** 每 5 s 输出一次 session.update() 的总耗时与最大耗时。 */
class HandlerStats {
  public:
    explicit HandlerStats(uint32_t now) : last_report_(now) {}

    void
    add(uint32_t start, uint32_t end) {
        ++calls_;
        total_ms_ += end - start;
        max_ms_ = std::max(max_ms_, end - start);
        if (end - last_report_ >= kReportMs) {
            std::fprintf(stderr, "handler: %u calls, %u ms total, %u ms max\n", calls_, total_ms_, max_ms_);
            *this = HandlerStats(end);
        }
    }

  private:
    uint32_t last_report_;
    uint32_t calls_ = 0;
    uint32_t total_ms_ = 0;
    uint32_t max_ms_ = 0;
};

bool
run(display::DisplaySession& session, EventWaiter& waiter) {
    lv_demo_benchmark_set_end_cb(on_benchmark_end);
    lv_demo_benchmark();
    demo_perf perf;
    demo_perf_start(&perf, session.handle(), lv_tick_posix_ms());
    HandlerStats stats(lv_tick_posix_ms());
    for (;;) {
        const uint32_t start = lv_tick_posix_ms();
        const int wait_ms = session.update();
        if (wait_ms < 0) {
            std::perror(session.error());
            return false;
        }
        const uint32_t now = lv_tick_posix_ms();
        if (finished) {
            demo_perf_finish(&perf, now);
            return true;
        }
        stats.add(start, now);
        demo_perf_update(&perf, now);
        switch (waiter.wait(-1, wait_ms)) {
            case EventWaiter::Event::Stop: return true;
            case EventWaiter::Event::Error: std::perror("event wait"); return false;
            default: break;
        }
    }
}
} // namespace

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
    bool ok = run(session, waiter);
    if (!session.close()) {
        std::perror(session.error());
        ok = false;
    }
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
