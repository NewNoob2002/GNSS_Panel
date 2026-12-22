#pragma once
#include <stdint.h>

namespace HAL {
/** @brief 三款 HC32 产品共用的 Function 强制关机时限。 */
inline constexpr uint16_t kForcedShutdownHoldMs = 2500U;
} // namespace HAL
