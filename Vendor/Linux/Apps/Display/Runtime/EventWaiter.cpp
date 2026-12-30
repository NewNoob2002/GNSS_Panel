#include "EventWaiter.h"

#include <cerrno>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/signalfd.h>
#include <unistd.h>

namespace display {

EventWaiter::~EventWaiter() {
    if (stop_fd_ >= 0) {
        ::close(stop_fd_);
        if (owns_signals_) {
            sigprocmask(SIG_SETMASK, &previous_mask_, nullptr);
        }
    }
}

bool
EventWaiter::open() {
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    if (sigprocmask(SIG_BLOCK, &signals, &previous_mask_) < 0) {
        return false;
    }
    stop_fd_ = signalfd(-1, &signals, SFD_CLOEXEC | SFD_NONBLOCK);
    if (stop_fd_ < 0) {
        const int error = errno;
        sigprocmask(SIG_SETMASK, &previous_mask_, nullptr);
        errno = error;
        return false;
    }
    owns_signals_ = true;
    return true;
}

bool
EventWaiter::open_manual() {
    stop_fd_ = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    return stop_fd_ >= 0;
}

void
EventWaiter::stop() const {
    (void)eventfd_write(stop_fd_, 1);
}

EventWaiter::Event
EventWaiter::wait(int input_fd, int timeout_ms) {
    pollfd fds[] = {{stop_fd_, POLLIN, 0}, {input_fd, POLLIN, 0}}; // poll 忽略负的 fd
    const int count = poll(fds, 2, timeout_ms);
    if (count < 0) {
        return errno == EINTR ? Event::Timeout : Event::Error;
    }
    if (fds[0].revents) {
        signalfd_siginfo info; // eventfd 只写入前 8 字节
        const ssize_t size = read(stop_fd_, &info, sizeof(info));
        if (size > 0) {
            return Event::Stop;
        }
        if (size < 0 && errno != EAGAIN && errno != EINTR) {
            return Event::Error;
        }
    }
    if (fds[1].revents & POLLNVAL) {
        errno = EBADF;
        return Event::Error;
    }
    // POLLERR/POLLHUP（设备拔出）同样交给读取方，由 read() 给出具体错误。
    return fds[1].revents ? Event::Input : Event::Timeout;
}

} // namespace display
