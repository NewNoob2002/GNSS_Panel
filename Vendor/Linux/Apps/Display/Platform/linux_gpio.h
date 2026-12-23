#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One line of a GPIO character device; shared by the display and button drivers. */
struct linux_gpio_pin {
    char chip[64];
    uint32_t offset;
};

/** Parse pin spec: "GPIO0_C5" (case-insensitive), "/dev/gpiochip0:21", or "0:21".
 * Returns -1 with errno EINVAL when the spec is malformed. */
int linux_gpio_parse_pin(const char* spec, struct linux_gpio_pin* pin);

#ifdef __cplusplus
}
#endif
