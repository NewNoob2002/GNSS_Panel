// GPIO pin spec parser test
#include "linux_gpio.h"

#include <assert.h>
#include <errno.h>
#include <string.h>

int main(void) {
    struct linux_gpio_pin pin;
    assert(linux_gpio_parse_pin("GPIO0_C5", &pin) == 0 && !strcmp(pin.chip, "/dev/gpiochip0") && pin.offset == 21);
    assert(linux_gpio_parse_pin("gpio1_c6", &pin) == 0 && !strcmp(pin.chip, "/dev/gpiochip1") && pin.offset == 22);
    assert(linux_gpio_parse_pin("GPIO2_A0", &pin) == 0 && !strcmp(pin.chip, "/dev/gpiochip2") && pin.offset == 0);
    assert(linux_gpio_parse_pin("GPIO4_D7", &pin) == 0 && !strcmp(pin.chip, "/dev/gpiochip4") && pin.offset == 31);
    assert(linux_gpio_parse_pin("/dev/gpiochip0:20", &pin) == 0 && !strcmp(pin.chip, "/dev/gpiochip0")
           && pin.offset == 20);
    assert(linux_gpio_parse_pin("1:22", &pin) == 0 && !strcmp(pin.chip, "/dev/gpiochip1") && pin.offset == 22);
    assert(linux_gpio_parse_pin("gpioA:5", &pin) == 0 && !strcmp(pin.chip, "gpioA") && pin.offset == 5);
    assert(linux_gpio_parse_pin("", &pin) < 0 && errno == EINVAL);
    assert(linux_gpio_parse_pin("GPIO0_E0", &pin) < 0 && errno == EINVAL);
    assert(linux_gpio_parse_pin("GPIO0_C8", &pin) < 0 && errno == EINVAL);
    assert(linux_gpio_parse_pin("GPIO0_C5extra", &pin) < 0 && errno == EINVAL);
    assert(linux_gpio_parse_pin("0:", &pin) < 0 && errno == EINVAL);
    assert(linux_gpio_parse_pin(":1", &pin) < 0 && errno == EINVAL);
    assert(linux_gpio_parse_pin("0:256", &pin) < 0 && errno == EINVAL);
    assert(linux_gpio_parse_pin("foo", &pin) < 0 && errno == EINVAL);
    return 0;
}
