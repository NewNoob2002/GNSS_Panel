#pragma once
#include "linux_button.h"
#include "linux_gpio.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Power/Function keys wired directly to two GPIO lines of one chip. */
struct linux_gpio_button {
    int fd; /* pollable; -1 when closed */
    int has_power;
    uint32_t power_offset, function_offset;
    unsigned held_at_open; /* keys not yet reported that were already pressed at open; bit 0 Power, bit 1 Function */
    unsigned long long opened_ms;
};

/** Request both lines as inputs with edge events in a single request, so their events share one ordered queue.
 * Pass NULL for power to request only the Function line.
 * Bias is left as configured by pinctrl. Needs the GPIO v2 ABI (Linux 5.10+).
 * Returns -1 with errno: EINVAL for the same line or different chips, EBUSY when a line is already owned
 * (e.g. by a gpio-keys node). */
int linux_gpio_button_open(struct linux_gpio_button* button, const struct linux_gpio_pin* power,
                           const struct linux_gpio_pin* function, int active_low);
void linux_gpio_button_close(struct linux_gpio_button* button);
/** Same contract as linux_button_read_timed(); keys held at open are reported first as presses.
 * Edges are not debounced here: ButtonGesture in the application already does it. */
int linux_gpio_button_read_timed(struct linux_gpio_button* button, unsigned long long* time_ms);

#ifdef __cplusplus
}
#endif
