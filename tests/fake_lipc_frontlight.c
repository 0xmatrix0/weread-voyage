/* Local GTK integration fixture for Kindle powerd's frontlight integer API. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int handle;

static int marked(const char *variable)
{
    const char *path = getenv(variable);
    return path && access(path, F_OK) == 0;
}

static void record_operation(const char *operation, int value)
{
    const char *path = getenv("WEREAD_TEST_LIGHT_OPERATIONS");
    if (!path) return;
    FILE *file = fopen(path, "a");
    if (!file) return;
    fprintf(file, "%s %d\n", operation, value);
    fclose(file);
}

static int valid_property(void *lipc, const char *service, const char *property)
{
    if (lipc == &handle && service && property &&
        !strcmp(service, "com.lab126.powerd") && !strcmp(property, "flIntensity"))
        return 1;
    record_operation("unexpected-property", 0);
    return 0;
}

void *LipcOpenNoName(void)
{
    return &handle;
}

void LipcClose(void *lipc)
{
    (void)lipc;
}

int LipcGetIntProperty(void *lipc, const char *service, const char *property, int *value)
{
    if (!valid_property(lipc, service, property) || !value) return -1;
    if (marked("WEREAD_TEST_LIGHT_FAIL_READ")) {
        record_operation("get-error", 0);
        return -1;
    }
    const char *path = getenv("WEREAD_TEST_LIGHT_STATE");
    FILE *file = path ? fopen(path, "r") : NULL;
    if (!file) return -1;
    int result = fscanf(file, "%d", value);
    fclose(file);
    if (result != 1) return -1;
    record_operation("get", *value);
    return 0;
}

int LipcSetIntProperty(void *lipc, const char *service, const char *property, int value)
{
    if (!valid_property(lipc, service, property)) return -1;
    if (marked("WEREAD_TEST_LIGHT_FAIL_WRITE")) {
        record_operation("set-error", value);
        return -1;
    }
    const char *path = getenv("WEREAD_TEST_LIGHT_STATE");
    FILE *file = path ? fopen(path, "w") : NULL;
    if (!file) return -1;
    fprintf(file, "%d\n", value);
    fclose(file);
    record_operation("set", value);
    if (marked("WEREAD_TEST_LIGHT_FAIL_READBACK")) {
        const char *marker = getenv("WEREAD_TEST_LIGHT_FAIL_READ");
        FILE *failure = marker ? fopen(marker, "w") : NULL;
        if (failure) fclose(failure);
    }
    return 0;
}
