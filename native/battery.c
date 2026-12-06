#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "battery.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

/* The Voyage's max77696 driver exposes its cached SOCAV in this read-only
 * attribute. Unlike a power-supply capacity request, reading it does not
 * initiate a fuel-gauge I2C transaction or depend on the Kindle framework. */
#ifndef BATTERY_CAPACITY_PATH
#define BATTERY_CAPACITY_PATH "/sys/devices/system/wario_battery/wario_battery0/battery_capacity"
#endif

static int whitespace(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

static int parse_percent(const char *data, size_t length, int *percent)
{
    size_t i = 0;
    int value = 0;

    while (i < length && whitespace(data[i])) ++i;
    if (i == length || data[i] < '0' || data[i] > '9') return 0;
    while (i < length && data[i] >= '0' && data[i] <= '9') {
        value = value * 10 + data[i++] - '0';
        if (value > 100) return 0;
    }
    while (i < length && whitespace(data[i])) ++i;
    if (i != length) return 0;

    *percent = value;
    return 1;
}

int battery_read_percent(int *percent)
{
    char data[16];
    struct stat info;
    ssize_t length = -1;

    if (!percent) return 0;
    int fd = open(BATTERY_CAPACITY_PATH, O_RDONLY | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) return 0;
    if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode))
        length = read(fd, data, sizeof(data));
    close(fd);

    /* Valid sysfs output is a short decimal line. Reject truncated or
     * malformed input rather than displaying a fabricated percentage. */
    if (length <= 0 || length >= (ssize_t)sizeof(data)) return 0;
    return parse_percent(data, (size_t)length, percent);
}
