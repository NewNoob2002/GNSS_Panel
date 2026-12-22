#include "EventWaiter.h"

#include <cerrno>
#include <poll.h>
#include <sys/signalfd.h>
#include <unistd.h>

namespace display {

EventWaiter::~EventWaiter() {
    if (signal_fd_ >= 0) {
        ::close(signal_fd_);
        sigprocmask(SIG_SETMASK, &previous_mask_, nullptr);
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
    signal_fd_ = signalfd(-1, &signals, SFD_CLOEXEC | SFD_NONBLOCK);
    if (signal_fd_ < 0) {
        const int error = errno;
        sigprocmask(SIG_SETMASK, &previous_mask_, nullptr);
        errno = error;
        return false;
    }
    return true;
}

EventWaiter::Event
EventWaiter::wait(int input_fd, int timeout_ms) {
    pollfd fds[] = {{signal_fd_, POLLIN, 0}, {input_fd, POLLIN, 0}}; // poll 忽略负的 fd
    const int count = poll(fds, 2, timeout_ms);
    if (count < 0) {
        return errno == EINTR ? Event::Timeout : Event::Error;
    }
    if (fds[0].revents) {
        signalfd_siginfo info;
        const ssize_t size = read(signal_fd_, &info, sizeof(info));
        if (size == static_cast<ssize_t>(sizeof(info))) {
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
