#pragma once
#include <cstdio>
#include <cstdlib>

/** 主机测试不应触发致命故障；真实实现见 Platform/System。 */
enum fault_reason_t { FAULT_DISPLAY = 4, FAULT_APP = 5 };

[[noreturn]] inline void
fault_reset(fault_reason_t reason, const void*) {
    std::fprintf(stderr, "unexpected fault_reset %d\n", static_cast<int>(reason));
    std::abort();
}
