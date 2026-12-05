/* Exercise the real backend with a local mock of the optional LIPC ABI. */
#define dlopen fake_dlopen
#define dlsym fake_dlsym
#define dlclose fake_dlclose
#include "../native/frontlight.c"
#undef dlopen
#undef dlsym
#undef dlclose

#include <assert.h>
#include <string.h>

struct LIPC { int reserved; };
static LIPC fake_handle;
static int fake_library;

static struct {
    int available;
    int open_fails;
    const char *missing_symbol;
    int actual_level;
    int forced_readback;
    int fail_get_on_call;
    int set_status;
    int libraries_opened;
    int libraries_closed;
    int handles_opened;
    int handles_closed;
    int reads;
    int writes;
    int last_written;
} mock;

static void reset_mock(int level)
{
    memset(&mock, 0, sizeof(mock));
    mock.available = 1;
    mock.actual_level = level;
    mock.forced_readback = -1;
}

static LIPC *fake_open(void)
{
    ++mock.handles_opened;
    return mock.open_fails ? NULL : &fake_handle;
}

static void fake_close(LIPC *handle)
{
    assert(handle == &fake_handle);
    ++mock.handles_closed;
}

static void check_property(LIPC *handle, const char *service, const char *property)
{
    assert(handle == &fake_handle);
    assert(strcmp(service, "com.lab126.powerd") == 0);
    /* Neither flAuto nor any other hardware preference is accessed. */
    assert(strcmp(property, "flIntensity") == 0);
}

static int fake_get(LIPC *handle, const char *service, const char *property, int *value)
{
    check_property(handle, service, property);
    if (++mock.reads == mock.fail_get_on_call)
        return 1;
    *value = mock.actual_level;
    return 0;
}

static int fake_set(LIPC *handle, const char *service, const char *property, int value)
{
    check_property(handle, service, property);
    assert(value >= 0 && value <= 24);
    ++mock.writes;
    mock.last_written = value;
    if (mock.set_status == 0)
        mock.actual_level = mock.forced_readback >= 0 ? mock.forced_readback : value;
    return mock.set_status;
}

void *fake_dlopen(const char *filename, int flags)
{
    assert(strcmp(filename, "liblipc.so.1") == 0);
    assert(flags & RTLD_NOW);
    ++mock.libraries_opened;
    return mock.available ? &fake_library : NULL;
}

void *fake_dlsym(void *library, const char *symbol)
{
    assert(library == &fake_library);
    if (mock.missing_symbol && !strcmp(symbol, mock.missing_symbol)) return NULL;
    if (!strcmp(symbol, "LipcOpenNoName")) return (void *)fake_open;
    if (!strcmp(symbol, "LipcClose")) return (void *)fake_close;
    if (!strcmp(symbol, "LipcGetIntProperty")) return (void *)fake_get;
    if (!strcmp(symbol, "LipcSetIntProperty")) return (void *)fake_set;
    assert(0);
    return NULL;
}

int fake_dlclose(void *library)
{
    assert(library == &fake_library);
    ++mock.libraries_closed;
    return 0;
}

static void test_optional_service(void)
{
    reset_mock(7);
    Frontlight *light = frontlight_new();
    int level = -1;
    assert(light && mock.libraries_opened == 0 && mock.handles_opened == 0);

    mock.available = 0;
    assert(frontlight_read(light, &level) == FRONTLIGHT_UNAVAILABLE);
    assert(level == -1 && mock.handles_opened == 0);

    mock.available = 1;
    mock.missing_symbol = "LipcSetIntProperty";
    assert(frontlight_read(light, &level) == FRONTLIGHT_UNAVAILABLE);
    assert(mock.handles_opened == 0 && mock.libraries_closed == 1);

    mock.missing_symbol = NULL;
    mock.open_fails = 1;
    assert(frontlight_step(light, 1, &level) == FRONTLIGHT_UNAVAILABLE);
    assert(mock.reads == 0 && mock.writes == 0);
    mock.open_fails = 0;
    assert(frontlight_read(light, &level) == FRONTLIGHT_OK && level == 7);
    assert(mock.handles_opened == 2);
    frontlight_free(light);
    assert(mock.handles_closed == 1 && mock.libraries_closed == 2);
    frontlight_free(NULL);
}

static void test_current_value_and_range(void)
{
    reset_mock(10);
    Frontlight *light = frontlight_new();
    int level = -1;
    assert(frontlight_read(light, &level) == FRONTLIGHT_OK && level == 10);

    /* The system may change its own level between consecutive touches. */
    mock.actual_level = 15;
    assert(frontlight_step(light, 1, &level) == FRONTLIGHT_OK);
    assert(level == 16 && mock.last_written == 16 && mock.reads == 3);
    assert(frontlight_step(light, -1, &level) == FRONTLIGHT_OK);
    assert(level == 15 && mock.last_written == 15 && mock.reads == 5);

    assert(frontlight_set(light, 24, &level) == FRONTLIGHT_OK && level == 24);
    assert(mock.last_written == 24 && mock.writes == 3);
    assert(frontlight_step(light, 1, &level) == FRONTLIGHT_OK && level == 24);
    assert(mock.writes == 3);
    assert(frontlight_set(light, 0, &level) == FRONTLIGHT_OK && level == 0);
    assert(frontlight_step(light, -1, &level) == FRONTLIGHT_OK && level == 0);
    assert(frontlight_set(light, 0, &level) == FRONTLIGHT_OK && level == 0);
    assert(mock.writes == 4);

    assert(frontlight_set(light, 25, &level) == FRONTLIGHT_UNAVAILABLE);
    assert(frontlight_set(light, -1, &level) == FRONTLIGHT_UNAVAILABLE);
    assert(frontlight_step(light, 2, &level) == FRONTLIGHT_UNAVAILABLE);
    assert(frontlight_step(light, 0, &level) == FRONTLIGHT_UNAVAILABLE);
    assert(frontlight_set(light, 10, NULL) == FRONTLIGHT_UNAVAILABLE);
    assert(mock.writes == 4 && level == 0);
    frontlight_free(light);
}

static void test_failed_reads_never_trigger_a_write(void)
{
    reset_mock(6);
    Frontlight *light = frontlight_new();
    int level = -1;
    mock.fail_get_on_call = 1;
    assert(frontlight_step(light, 1, &level) == FRONTLIGHT_UNAVAILABLE);
    assert(mock.writes == 0 && level == -1 && mock.handles_closed == 1);

    mock.actual_level = 25;
    assert(frontlight_set(light, 10, &level) == FRONTLIGHT_UNAVAILABLE);
    assert(mock.writes == 0 && level == -1 && mock.handles_closed == 2);

    mock.actual_level = 6;
    assert(frontlight_read(light, &level) == FRONTLIGHT_OK && level == 6);
    assert(mock.handles_opened == 3);
    frontlight_free(light);
}

static void test_report_different_actual_value(void)
{
    reset_mock(8);
    Frontlight *light = frontlight_new();
    int level = -1;

    mock.set_status = 1;
    assert(frontlight_step(light, 1, &level) == FRONTLIGHT_DIFFERENT);
    assert(level == 8 && mock.reads == 2 && mock.writes == 1);

    mock.set_status = 0;
    mock.forced_readback = 11;
    assert(frontlight_set(light, 14, &level) == FRONTLIGHT_DIFFERENT);
    assert(level == 11 && mock.last_written == 14 && mock.writes == 2);

    mock.fail_get_on_call = mock.reads + 2; /* post-write read fails */
    assert(frontlight_set(light, 15, &level) == FRONTLIGHT_UNAVAILABLE);
    assert(level == 11 && mock.writes == 3);
    assert(mock.handles_closed == 1);
    frontlight_free(light);
}

int main(void)
{
    test_optional_service();
    test_current_value_and_range();
    test_failed_reads_never_trigger_a_write();
    test_report_different_actual_value();
    return 0;
}
