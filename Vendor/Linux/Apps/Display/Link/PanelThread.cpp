#include "panel_link.h"

#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdlib>
#include <getopt.h>
#include <mutex>
#include <pthread.h>
#include <string>
#include <unistd.h>
#include <vector>

#include "EventWaiter.h"
#include "Log.h"
#include "Options.h"
#include "PanelAdapter.h"
#include "PanelLoop.h"

namespace {

constexpr auto kStopTimeout = std::chrono::seconds(3);

struct PanelThread {
    enum class State { Opening, Running, Exited, Dead };

    std::vector<std::string> arguments; // options 中的字符串指向这里
    display::Options options;
    display::EventWaiter waiter;
    panel_log_t log = nullptr;
    pthread_t thread{};

    std::mutex mutex;
    std::condition_variable changed;
    State state = State::Opening;
    int error = 0;

    void
    enter(State next, int code = 0) {
        const std::lock_guard<std::mutex> lock(mutex);
        state = next;
        error = code;
        changed.notify_all();
    }
};

// 由启停线程持有；面板线程停不下来时有意不释放，因为它可能仍在使用。
std::mutex g_mutex;
PanelThread* g_panel = nullptr;
thread_local PanelThread* t_panel = nullptr; // 仅在面板线程中非空

void
write_log(AppLogLevel level, const char* module, const char* message, void* context) {
    static_cast<PanelThread*>(context)->log(level, module, message);
}

void*
panel_main(void* argument) {
    auto* self = static_cast<PanelThread*>(argument);
    t_panel = self;
    if (self->log) {
        app_log_set_sink(write_log, self);
    }
    panel::PanelAdapter adapter;
    const bool ok =
        panel::run_panel(self->options, self->waiter, &adapter, [self] { self->enter(PanelThread::State::Running); });
    const int error = ok ? 0 : errno;
    app_log_set_sink(nullptr, nullptr);
    self->enter(PanelThread::State::Exited, error);
    return nullptr;
}

/** 借用命令行解析，板型预设与取值检查只有一份；保留调用方的 getopt 状态。 */
bool
parse_config(const panel_config_t* config, PanelThread& panel) {
    panel.arguments = {"panel"};
    if (config && config->board) {
        panel.arguments.insert(panel.arguments.end(), {"--board", config->board});
    }
    if (config && config->input) {
        panel.arguments.insert(panel.arguments.end(), {"--input", config->input});
    }
    std::vector<char*> argv;
    for (std::string& argument : panel.arguments) {
        argv.push_back(argument.data());
    }
    argv.push_back(nullptr);
    const int saved_optind = optind, saved_opterr = opterr;
    const auto result = display::parse_options(static_cast<int>(argv.size() - 1), argv.data(),
                                               display::CommandLine::App, panel.options);
    optind = saved_optind;
    opterr = saved_opterr;
    return result == display::ParseResult::Ok;
}

/** 新线程继承创建者的信号屏蔽字，因此创建期间屏蔽全部信号，信号仍只由业务线程处理。 */
int
create_blocked(PanelThread& panel) {
    sigset_t all, previous;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &previous);
    const int error = pthread_create(&panel.thread, nullptr, panel_main, &panel);
    pthread_sigmask(SIG_SETMASK, &previous, nullptr);
    if (error == 0) {
        (void)pthread_setname_np(panel.thread, "panel");
    }
    return error;
}

int
fail(int error) {
    errno = error;
    return -1;
}

} // namespace

/**
 * 面板内部的致命错误只停住面板线程，不终止业务进程。
 * 此处无法安全展开 LVGL 的 C 栈，所以线程就地休眠，屏幕与按键不释放。
 */
void
app_fatal(const char* module, const char* reason) {
    app_log_write(APP_LOG_ERROR, module ? module : "App", "fatal: %s", reason ? reason : "unknown");
    if (!t_panel) {
        std::abort();
    }
    t_panel->enter(PanelThread::State::Dead);
    for (;;) {
        pause();
    }
}

extern "C" {

int
panel_start(const panel_config_t* config) {
    const std::lock_guard<std::mutex> lock(g_mutex);
    if (g_panel) {
        return fail(EBUSY);
    }
    auto* panel = new PanelThread;
    if (!parse_config(config, *panel)) {
        delete panel;
        return fail(EINVAL);
    }
    panel->log = config ? config->log : nullptr;
    int error = panel->waiter.open_manual() ? create_blocked(*panel) : errno;
    if (error == 0) {
        std::unique_lock<std::mutex> state(panel->mutex);
        panel->changed.wait(state, [panel] { return panel->state != PanelThread::State::Opening; });
        if (panel->state != PanelThread::State::Exited) {
            g_panel = panel;
            return 0;
        }
        error = panel->error ? panel->error : EIO;
        state.unlock();
        pthread_join(panel->thread, nullptr);
    }
    delete panel;
    return fail(error);
}

bool
panel_running(void) {
    const std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_panel) {
        return false;
    }
    const std::lock_guard<std::mutex> state(g_panel->mutex);
    return g_panel->state == PanelThread::State::Running;
}

int
panel_stop(void) {
    const std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_panel) {
        return 0;
    }
    g_panel->waiter.stop();
    {
        std::unique_lock<std::mutex> state(g_panel->mutex);
        g_panel->changed.wait_for(state, kStopTimeout, [] { return g_panel->state != PanelThread::State::Running; });
        if (g_panel->state != PanelThread::State::Exited) {
            return fail(ETIMEDOUT);
        }
    }
    pthread_join(g_panel->thread, nullptr);
    delete g_panel;
    g_panel = nullptr;
    return 0;
}

} // extern "C"
