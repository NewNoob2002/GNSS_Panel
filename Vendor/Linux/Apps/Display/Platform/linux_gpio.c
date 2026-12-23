#include "linux_gpio.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int parse_uint(const char* text, size_t len, unsigned long max, unsigned long* out) {
    if (!text || !len || len >= 16)
        return -1;
    char buf[16];
    for (size_t i = 0; i < len; ++i) {
        if (!isdigit((unsigned char)text[i]))
            return -1;
        buf[i] = text[i];
    }
    buf[len] = '\0';
    errno = 0;
    char* end = NULL;
    unsigned long val = strtoul(buf, &end, 10);
    if (errno || !end || *end || val > max)
        return -1;
    *out = val;
    return 0;
}

int linux_gpio_parse_pin(const char* spec, struct linux_gpio_pin* pin) {
    if (!spec || !spec[0] || !pin) {
        errno = EINVAL;
        return -1;
    }
    memset(pin, 0, sizeof(*pin));
    /* Format 1: <chip>:<offset> or <bank>:<offset> */
    const char* colon = strrchr(spec, ':');
    if (colon) {
        if (colon == spec || colon[1] == '\0') {
            errno = EINVAL;
            return -1;
        }
        unsigned long offset = 0;
        if (parse_uint(colon + 1, strlen(colon + 1), 255, &offset) < 0) {
            errno = EINVAL;
            return -1;
        }
        size_t plen = (size_t)(colon - spec);
        unsigned long bank = 0;
        if (parse_uint(spec, plen, 99, &bank) == 0) {
            snprintf(pin->chip, sizeof(pin->chip), "/dev/gpiochip%lu", bank);
        } else {
            if (plen >= sizeof(pin->chip)) {
                errno = EINVAL;
                return -1;
            }
            memcpy(pin->chip, spec, plen);
            pin->chip[plen] = '\0';
        }
        pin->offset = (uint32_t)offset;
        return 0;
    }
    /* Format 2: GPIO<bank>_<A-D><0-7>, e.g. GPIO0_C5 / gpio1_c6 */
    if ((spec[0] == 'G' || spec[0] == 'g') && (spec[1] == 'P' || spec[1] == 'p')
        && (spec[2] == 'I' || spec[2] == 'i') && (spec[3] == 'O' || spec[3] == 'o')) {
        const char* underscore = strchr(spec + 4, '_');
        unsigned long bank = 0;
        if (!underscore || parse_uint(spec + 4, (size_t)(underscore - (spec + 4)), 99, &bank) < 0) {
            errno = EINVAL;
            return -1;
        }
        const char* p = underscore + 1;
        char group = (char)toupper((unsigned char)p[0]);
        if (group < 'A' || group > 'D' || p[1] < '0' || p[1] > '7' || p[2] != '\0') {
            errno = EINVAL;
            return -1;
        }
        snprintf(pin->chip, sizeof(pin->chip), "/dev/gpiochip%lu", bank);
        pin->offset = (uint32_t)((group - 'A') * 8 + (p[1] - '0'));
        return 0;
    }
    errno = EINVAL;
    return -1;
}
