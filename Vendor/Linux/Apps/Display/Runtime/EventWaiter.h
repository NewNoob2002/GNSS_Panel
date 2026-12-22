#pragma once
#include <csignal>

namespace display {

/**
 * 主循环的唯一阻塞点：同时等待 SIGINT/SIGTERM、输入设备与超时。
 * 信号经 signalfd 读取，不使用异步信号处理函数；因此须在创建线程之前 open()。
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

    /** 最多等待 timeout_ms；input_fd 为 -1 表示没有输入设备。Error 时设置 errno。 */
    Event wait(int input_fd, int timeout_ms);

  private:
    int signal_fd_ = -1;
    sigset_t previous_mask_{};
};

} // namespace display
