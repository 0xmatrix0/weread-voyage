#define _POSIX_C_SOURCE 200809L
#include "fsr_input.h"
#include "fsr_input_retry.h"
#include "fsr_key_state.h"

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#define BITS_PER_WORD (sizeof(unsigned long) * CHAR_BIT)
#define BITMAP_WORDS(maximum) ((maximum) / BITS_PER_WORD + 1)
#define FSR_NAME "fsr_keypad"

/* Public GLib 2 ABI. The host loads the device's own GLib library globally. */
typedef void GIOChannel;
typedef int gboolean;
typedef unsigned int guint;
typedef unsigned int GIOCondition;
typedef void *gpointer;
typedef gboolean (*GIOFunc)(GIOChannel *, GIOCondition, gpointer);

#define FALSE 0
#define TRUE 1
#define G_IO_IN POLLIN
#define G_IO_ERR POLLERR
#define G_IO_HUP POLLHUP
#define G_IO_NVAL POLLNVAL

#define GLIB_API(F) \
    F(GIOChannel *, g_io_channel_unix_new, (int)) \
    F(void, g_io_channel_set_close_on_unref, (GIOChannel *, gboolean)) \
    F(void, g_io_channel_unref, (GIOChannel *)) \
    F(guint, g_io_add_watch, (GIOChannel *, GIOCondition, GIOFunc, gpointer)) \
    F(gboolean, g_source_remove, (guint))

#define DECLARE(ret, name, arguments) ret (*name) arguments;
static struct { GLIB_API(DECLARE) } glib;
#undef DECLARE

struct FsrInput {
    int fd;
    FsrInputRetry retry;
    int grabbed;
    guint watch;
    unsigned blocked_system_keys;
    unsigned seen_raw_keys;
    unsigned seen_raw_presses;
    FsrInputTurn turn;
    FsrInputLogger logger;
    void *context;
    FsrKeyState keys;
};

static void diagnose(FsrInput *input, const char *message)
{
    if (input->logger)
        input->logger(input->context, message);
}

static void diagnose_errno(FsrInput *input, const char *operation, int error)
{
    char message[128];

    if (input->logger) {
        snprintf(message, sizeof(message), "input evdev %s failed errno=%d", operation, error);
        diagnose(input, message);
    }
}

static gboolean load_glib(void)
{
#define LOAD(ret, name, arguments) \
    glib.name = (__typeof__(glib.name)) dlsym(RTLD_DEFAULT, #name); \
    if (!glib.name) return FALSE;
    GLIB_API(LOAD)
#undef LOAD
    return TRUE;
}

static int test_bit(const unsigned long *bitmap, unsigned bit)
{
    return (bitmap[bit / BITS_PER_WORD] >> (bit % BITS_PER_WORD)) & 1UL;
}

static gboolean is_event_name(const char *name)
{
    const char *number = name + 5;
    return strncmp(name, "event", 5) == 0 && *number &&
           strspn(number, "0123456789") == strlen(number);
}

static gboolean has_fsr_name(const char *event_name)
{
    char path[PATH_MAX];
    char name[64];
    FILE *file;
    gboolean matches = FALSE;

    snprintf(path, sizeof(path), "/sys/class/input/%s/device/name", event_name);
    file = fopen(path, "r");
    if (!file)
        return FALSE;
    if (fgets(name, sizeof(name), file)) {
        name[strcspn(name, "\r\n")] = '\0';
        matches = strcmp(name, FSR_NAME) == 0;
    }
    fclose(file);
    return matches;
}

static gboolean verify_fsr_device(FsrInput *input, int fd)
{
    struct stat statbuf;
    char name[64] = {0};
    unsigned long events[BITMAP_WORDS(EV_MAX)] = {0};
    unsigned long keys[BITMAP_WORDS(KEY_MAX)] = {0};
    unsigned code;

    if (fstat(fd, &statbuf) < 0) {
        diagnose_errno(input, "fstat", errno);
        return FALSE;
    }
    if (!S_ISCHR(statbuf.st_mode)) {
        diagnose(input, "input evdev rejected non-character device");
        return FALSE;
    }
    if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) < 0) {
        diagnose_errno(input, "EVIOCGNAME", errno);
        return FALSE;
    }
    if (strcmp(name, FSR_NAME) != 0) {
        diagnose(input, "input evdev rejected driver-name mismatch");
        return FALSE;
    }
    if (ioctl(fd, EVIOCGBIT(0, sizeof(events)), events) < 0) {
        diagnose_errno(input, "EVIOCGBIT events", errno);
        return FALSE;
    }
    if (!test_bit(events, EV_KEY)) {
        diagnose(input, "input evdev rejected missing key event capability");
        return FALSE;
    }

    /* Never grab an input device that also supplies unrelated keys or
     * non-key input. EV_MSC and EV_REP may accompany key records. */
    for (code = 0; code <= EV_MAX; ++code) {
        if (test_bit(events, code) && code != EV_KEY && code != EV_SYN &&
            code != EV_MSC && code != EV_REP) {
            diagnose(input, "input evdev rejected non-key capability");
            return FALSE;
        }
    }
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0) {
        diagnose_errno(input, "EVIOCGBIT keys", errno);
        return FALSE;
    }
    if (!test_bit(keys, FSR_KEY_PREVIOUS) || !test_bit(keys, FSR_KEY_NEXT)) {
        diagnose(input, "input evdev rejected missing previous/next key capabilities");
        return FALSE;
    }
    for (code = 0; code <= KEY_MAX; ++code) {
        if (test_bit(keys, code) && code != FSR_KEY_PREVIOUS && code != FSR_KEY_NEXT) {
            diagnose(input, "input evdev rejected unrelated key capability");
            return FALSE;
        }
    }
    return TRUE;
}

static int find_fsr_device(FsrInput *input)
{
    DIR *directory = opendir("/sys/class/input");
    struct dirent *entry;
    char path[PATH_MAX];
    int result = -1;
    int candidates = 0;

    if (!directory) {
        diagnose_errno(input, "input device discovery", errno);
        return -1;
    }
    while ((entry = readdir(directory)) != NULL) {
        int fd;
        if (!is_event_name(entry->d_name) || !has_fsr_name(entry->d_name))
            continue;
        if (++candidates > 1) {
            /* Leave routing to the window system if the keypad is ambiguous. */
            if (result >= 0)
                close(result);
            result = -1;
            diagnose(input, "input evdev rejected ambiguous FSR devices");
            break;
        }
        snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);
        fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) {
            diagnose_errno(input, "open FSR device", errno);
            continue;
        }
        if (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) {
            diagnose_errno(input, "set close-on-exec", errno);
            close(fd);
            continue;
        }
        if (!verify_fsr_device(input, fd)) {
            close(fd);
            continue;
        }
        result = fd;
    }
    closedir(directory);
    if (candidates == 0)
        diagnose(input, "input evdev unavailable: fsr_keypad not discovered");
    else if (result >= 0)
        diagnose(input, "input evdev FSR device verified (104/109 only)");
    return result;
}

static gboolean synchronize_keys(FsrInput *input, int fd)
{
    unsigned long keys[BITMAP_WORDS(KEY_MAX)] = {0};

    if (ioctl(fd, EVIOCGKEY(sizeof(keys)), keys) < 0) {
        diagnose_errno(input, "EVIOCGKEY", errno);
        return FALSE;
    }
    fsr_keys_reset(&input->keys, test_bit(keys, FSR_KEY_PREVIOUS),
                   test_bit(keys, FSR_KEY_NEXT));
    return TRUE;
}

static gboolean discard_pending_events(int fd)
{
    struct input_event events[32];
    int attempts;

    /* Opening may have queued records before the grab. Start from a fresh
     * key state and bound the drain in case a device is continuously noisy. */
    for (attempts = 0; attempts < 32; ++attempts) {
        ssize_t bytes = read(fd, events, sizeof(events));
        if (bytes < 0 && errno == EAGAIN)
            return TRUE;
        if (bytes < 0 && errno == EINTR)
            continue;
        if (bytes <= 0 || bytes % sizeof(struct input_event) != 0)
            return FALSE;
    }
    return FALSE;
}

static void close_device(FsrInput *input)
{
    if (input->fd >= 0) {
        if (input->grabbed) {
            char message[128];
            /* A key still held at takeover back to X11 is part of the same
             * physical press; do not turn again on a resumed native press. */
            synchronize_keys(input, input->fd);
            input->blocked_system_keys |= fsr_keys_held_mask(&input->keys);
            ioctl(input->fd, EVIOCGRAB, 0);
            input->grabbed = FALSE;
            if (input->logger) {
                snprintf(message, sizeof(message),
                         "input evdev ended seen_raw_keys=%u raw_presses=%u",
                         input->seen_raw_keys, input->seen_raw_presses);
                diagnose(input, message);
            }
        }
        close(input->fd);
        input->fd = -1;
    }
    input->seen_raw_keys = 0;
    input->seen_raw_presses = 0;
    fsr_keys_reset(&input->keys, 0, 0);
}

static gboolean event_ready(GIOChannel *channel, GIOCondition condition, gpointer data)
{
    FsrInput *input = data;
    struct input_event event;
    ssize_t bytes;

    (void)channel;
    if (condition & (G_IO_ERR | G_IO_HUP | G_IO_NVAL)) {
        diagnose(input, "input evdev lost device notification");
        goto lost_device;
    }
    bytes = read(input->fd, &event, sizeof(event));
    if (bytes < 0 && (errno == EAGAIN || errno == EINTR))
        return TRUE;
    if (bytes != (ssize_t)sizeof(event)) {
        if (bytes < 0)
            diagnose_errno(input, "read", errno);
        else
            diagnose(input, "input evdev incomplete input record");
        goto lost_device;
    }

    if (event.type == EV_SYN) {
        if (event.code == SYN_DROPPED) {
            diagnose(input, "input evdev event stream dropped; resynchronizing");
            input->keys.desynchronized = 1;
        }
        else if (event.code == SYN_REPORT && input->keys.desynchronized &&
                 !synchronize_keys(input, input->fd))
            goto lost_device;
    } else if (event.type == EV_KEY) {
        if (event.code == FSR_KEY_PREVIOUS || event.code == FSR_KEY_NEXT) {
            if (input->seen_raw_keys == 0 && input->logger) {
                char message[96];
                snprintf(message, sizeof(message),
                         "input evdev seen_raw_keys=1 first_key=%u value=%d",
                         event.code, event.value);
                diagnose(input, message);
            }
            ++input->seen_raw_keys;
            if (event.value == 1)
                ++input->seen_raw_presses;
        }
        int direction = fsr_keys_handle(&input->keys, event.code, event.value);
        if (direction && input->turn) {
            /* The callback may synchronously release the grab, so don't
             * access input again until GLib dispatches another event. */
            input->turn(input->context, direction);
        }
    }
    return TRUE;

lost_device:
    input->watch = 0;
    close_device(input);
    return FALSE;
}

FsrInput *fsr_input_new(FsrInputTurn turn, void *context)
{
    FsrInput *input;
    if (!turn || !load_glib())
        return NULL;
    input = calloc(1, sizeof(*input));
    if (!input)
        return NULL;
    input->fd = -1;
    input->turn = turn;
    input->context = context;
    return input;
}

void fsr_input_set_logger(FsrInput *input, FsrInputLogger logger)
{
    if (input)
        input->logger = logger;
}

int fsr_input_is_active(const FsrInput *input)
{
    return input && input->fd >= 0 && input->watch != 0;
}

int fsr_input_block_system_key(FsrInput *input, int direction, int pressed)
{
    if (!input)
        return FALSE;
    return fsr_keys_block_system(&input->blocked_system_keys, direction, pressed,
                                 fsr_input_is_active(input));
}

int fsr_input_set_active(FsrInput *input, int active)
{
    GIOChannel *channel;

    if (!input)
        return FALSE;
    if (!active) {
        input->retry.attempted = FALSE;
        if (input->watch) {
            glib.g_source_remove(input->watch);
            input->watch = 0;
        }
        close_device(input);
        return FALSE;
    }
    if (fsr_input_is_active(input))
        return TRUE;
    /* A transient failure to grab the FSR during an application switch should
     * recover even if the reader stays focused. Limit attempts while eligible;
     * losing eligibility resets the delay and releases all device resources. */
    if (!fsr_retry_due(&input->retry, time(NULL)))
        return FALSE;
    input->fd = find_fsr_device(input);
    if (input->fd < 0)
        return FALSE;
    if (ioctl(input->fd, EVIOCGRAB, 1) < 0) {
        diagnose_errno(input, "EVIOCGRAB", errno);
        close_device(input);
        return FALSE;
    }
    input->grabbed = TRUE;
    if (!discard_pending_events(input->fd)) {
        diagnose(input, "input evdev could not drain initial events");
        close_device(input);
        return FALSE;
    }
    if (!synchronize_keys(input, input->fd)) {
        close_device(input);
        return FALSE;
    }
    channel = glib.g_io_channel_unix_new(input->fd);
    if (!channel) {
        diagnose(input, "input evdev GLib channel unavailable");
        close_device(input);
        return FALSE;
    }
    glib.g_io_channel_set_close_on_unref(channel, FALSE);
    input->watch = glib.g_io_add_watch(channel, G_IO_IN | G_IO_ERR | G_IO_HUP | G_IO_NVAL,
                                       event_ready, input);
    glib.g_io_channel_unref(channel);
    if (!input->watch) {
        diagnose(input, "input evdev GLib watch unavailable");
        close_device(input);
        return FALSE;
    }
    input->blocked_system_keys = 0;
    return TRUE;
}

void fsr_input_free(FsrInput *input)
{
    if (input) {
        fsr_input_set_active(input, FALSE);
        free(input);
    }
}
