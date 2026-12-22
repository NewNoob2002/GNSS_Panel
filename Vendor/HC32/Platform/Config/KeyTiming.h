#pragma once
#include <stdint.h>

namespace HAL {
/** @brief 三款 HC32 产品共用的 Function 强制关机时限。 */
inline constexpr uint16_t kForcedShutdownHoldMs = 2500U;
/** @brief 读取同一强制关机计时器的已按住时长，now 使用 millis() 时基。 */
uint32_t Key_FunctionHeldMs(uint32_t now);
} // namespace HAL
