#pragma once
#include <csignal>

namespace display {

/**
 * 主循环的唯一阻塞点：同时等待停止通知、输入设备与超时。
 *
 * 停止通知有两种来源，二选一：独立程序用 open() 接管 SIGINT/SIGTERM（经 signalfd 读取，不使用异步信号处理函数，
 * 因此须在创建线程之前调用）；作为线程运行时用 open_manual()，不改动信号，由其他线程调用 stop()。
 */
class EventWaiter {
  public:
    enum class Event { Timeout, Input, Stop, Error };

    EventWaiter() = default;
    ~EventWaiter();
    EventWaiter(const EventWaiter&) = delete;
    EventWaiter& operator=(const EventWaiter&) = delete;

    /** 阻塞退出信号并创建 signalfd；失败时设置 errno。 */
    bool open();

    /** 只响应 stop()，不接管信号；失败时设置 errno。 */
    bool open_manual();

    /** 使 wait() 返回 Stop；仅用于 open_manual()，可在任意线程调用。 */
    void stop() const;

    /** 最多等待 timeout_ms；input_fd 为 -1 表示没有输入设备。Error 时设置 errno。 */
    Event wait(int input_fd, int timeout_ms);

  private:
    int stop_fd_ = -1; // signalfd 或 eventfd
    bool owns_signals_ = false;
    sigset_t previous_mask_{};
};

} // namespace display
