#include "frontlight_internal.h"

#include <dlfcn.h>
#include <stdlib.h>

#define POWERD_SERVICE "com.lab126.powerd"
#define INTENSITY_PROPERTY "flIntensity"
#define LIPC_OK 0

/* The public LIPC C ABI uses an opaque handle and an integer return status.
 * Open a separate handle only when the native frontlight panel is used. */
typedef struct LIPC LIPC;

struct Frontlight {
    void *library;
    LIPC *handle;
    LIPC *(*open)(void);
    void (*close)(LIPC *);
    int (*get_int)(LIPC *, const char *, const char *, int *);
    int (*set_int)(LIPC *, const char *, const char *, int);
};

static int load_lipc(Frontlight *light)
{
    void *library = dlopen("liblipc.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!library)
        return 0;

    light->open = (__typeof__(light->open))dlsym(library, "LipcOpenNoName");
    light->close = (__typeof__(light->close))dlsym(library, "LipcClose");
    light->get_int = (__typeof__(light->get_int))dlsym(library, "LipcGetIntProperty");
    light->set_int = (__typeof__(light->set_int))dlsym(library, "LipcSetIntProperty");
    if (!light->open || !light->close || !light->get_int || !light->set_int) {
        dlclose(library);
        return 0;
    }

    light->library = library;
    return 1;
}

static int open_lipc(Frontlight *light)
{
    if (!light->library && !load_lipc(light))
        return 0;
    if (!light->handle)
        light->handle = light->open();
    return light->handle != NULL;
}

static void close_handle(Frontlight *light)
{
    if (light->handle) {
        light->close(light->handle);
        light->handle = NULL;
    }
}

static int valid_level(int level)
{
    return level >= FRONTLIGHT_MIN_LEVEL && level <= FRONTLIGHT_MAX_LEVEL;
}

Frontlight *frontlight_new(void)
{
    return calloc(1, sizeof(Frontlight));
}

void frontlight_free(Frontlight *light)
{
    if (!light)
        return;
    close_handle(light);
    if (light->library)
        dlclose(light->library);
    free(light);
}

FrontlightResult frontlight_read(Frontlight *light, int *level)
{
    int current = -1;

    if (!light || !level || !open_lipc(light))
        return FRONTLIGHT_UNAVAILABLE;
    if (light->get_int(light->handle, POWERD_SERVICE, INTENSITY_PROPERTY, &current) != LIPC_OK ||
        !valid_level(current)) {
        close_handle(light);
        return FRONTLIGHT_UNAVAILABLE;
    }
    *level = current;
    return FRONTLIGHT_OK;
}

FrontlightResult frontlight_apply_plan(Frontlight *light, int offset, int lower,
                                       int upper, int *level,
                                       FrontlightProceed proceed, void *context)
{
    int current, target, status, observed;

    if (!level || !valid_level(lower) || !valid_level(upper) || lower > upper ||
        offset < -FRONTLIGHT_MAX_LEVEL || offset > FRONTLIGHT_MAX_LEVEL ||
        (proceed && !proceed(context)) || frontlight_read(light, &current) != FRONTLIGHT_OK)
        return FRONTLIGHT_UNAVAILABLE;

    target = current + offset;
    if (target < lower) target = lower;
    if (target > upper) target = upper;

    if (target == current) {
        *level = current;
        return FRONTLIGHT_OK;
    }

    /* Powerd maps this logical setting to the appropriate device response.
     * Its automatic-brightness mode and preferences are left to the system. */
    if (proceed && !proceed(context))
        return FRONTLIGHT_UNAVAILABLE;
    status = light->set_int(light->handle, POWERD_SERVICE, INTENSITY_PROPERTY, target);
    if (proceed && !proceed(context))
        return FRONTLIGHT_UNAVAILABLE;
    if (frontlight_read(light, &observed) != FRONTLIGHT_OK)
        return FRONTLIGHT_UNAVAILABLE;

    *level = observed;
    if (status != LIPC_OK || observed != target)
        return FRONTLIGHT_DIFFERENT;
    return FRONTLIGHT_OK;
}

FrontlightResult frontlight_set(Frontlight *light, int target, int *level)
{
    return frontlight_apply_plan(light, 0, target, target, level, NULL, NULL);
}

FrontlightResult frontlight_step(Frontlight *light, int delta, int *level)
{
    if (delta != -1 && delta != 1)
        return FRONTLIGHT_UNAVAILABLE;
    return frontlight_apply_plan(light, delta, FRONTLIGHT_MIN_LEVEL,
                                 FRONTLIGHT_MAX_LEVEL, level, NULL, NULL);
}
