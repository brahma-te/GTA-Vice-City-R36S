#pragma once
/* Read the decimal millidegrees reported by thermal_zone0/temp. Avoid
 * requiring glibc 2.38 just for the C23 version of strtol in atoi. */
static inline int read_millidegrees(const char *s) {
    if (!s || *s < '0' || *s > '9') return 0;
    unsigned v = 0;
    do {
        v = v * 10 + (unsigned)(*s++ - '0');
        if (v >= 130000) return 0;
    } while (*s >= '0' && *s <= '9');
    if (*s == '\n') ++s;
    return *s ? 0 : (int)v;
}
