#define _POSIX_C_SOURCE 200809L
#define dlopen async_dlopen
#define dlsym async_dlsym
#define dlclose async_dlclose
#include "../native/frontlight.c"
#undef dlopen
#undef dlsym
#undef dlclose

#include "../native/frontlight_async.h"
#include <assert.h>
#include <pthread.h>
#include <string.h>
#include <time.h>

struct LIPC { int reserved; };
static LIPC fake_handle;
static int fake_library;
static pthread_mutex_t mock_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t mock_condition = PTHREAD_COND_INITIALIZER;

static struct {
    int level;
    int reads;
    int writes;
    int written[8];
    int block_read;
    int block_write;
    int gate_entered;
    int gate_released;
    int library_closed;
} mock;

static void reset_mock(int level)
{
    pthread_mutex_lock(&mock_mutex);
    memset(&mock, 0, sizeof(mock));
    mock.level = level;
    pthread_mutex_unlock(&mock_mutex);
}

static void wait_for_counter(int *value, int expected)
{
    struct timespec deadline;
    assert(clock_gettime(CLOCK_REALTIME, &deadline) == 0);
    deadline.tv_sec += 5;
    pthread_mutex_lock(&mock_mutex);
    while (*value < expected)
        assert(pthread_cond_timedwait(&mock_condition, &mock_mutex, &deadline) == 0);
    pthread_mutex_unlock(&mock_mutex);
}

static void release_gate(void)
{
    pthread_mutex_lock(&mock_mutex);
    mock.gate_released = 1;
    pthread_cond_broadcast(&mock_condition);
    pthread_mutex_unlock(&mock_mutex);
}

static void wait_on_gate(void)
{
    mock.gate_entered = 1;
    pthread_cond_broadcast(&mock_condition);
    while (!mock.gate_released)
        pthread_cond_wait(&mock_condition, &mock_mutex);
}

static void check_property(LIPC *handle, const char *service, const char *property)
{
    assert(handle == &fake_handle);
    assert(strcmp(service, "com.lab126.powerd") == 0);
    assert(strcmp(property, "flIntensity") == 0);
}

static LIPC *fake_open(void) { return &fake_handle; }
static void fake_close(LIPC *handle) { assert(handle == &fake_handle); }

static int fake_get(LIPC *handle, const char *service, const char *property, int *level)
{
    check_property(handle, service, property);
    pthread_mutex_lock(&mock_mutex);
    if (++mock.reads == mock.block_read) wait_on_gate();
    *level = mock.level;
    pthread_cond_broadcast(&mock_condition);
    pthread_mutex_unlock(&mock_mutex);
    return 0;
}

static int fake_set(LIPC *handle, const char *service, const char *property, int level)
{
    check_property(handle, service, property);
    pthread_mutex_lock(&mock_mutex);
    assert(mock.writes < (int)(sizeof(mock.written) / sizeof(mock.written[0])));
    mock.written[mock.writes++] = level;
    if (mock.writes == mock.block_write) wait_on_gate();
    mock.level = level;
    pthread_cond_broadcast(&mock_condition);
    pthread_mutex_unlock(&mock_mutex);
    return 0;
}

void *async_dlopen(const char *name, int flags)
{
    assert(strcmp(name, "liblipc.so.1") == 0 && (flags & RTLD_NOW));
    return &fake_library;
}

void *async_dlsym(void *library, const char *symbol)
{
    assert(library == &fake_library);
    if (!strcmp(symbol, "LipcOpenNoName")) return (void *)fake_open;
    if (!strcmp(symbol, "LipcClose")) return (void *)fake_close;
    if (!strcmp(symbol, "LipcGetIntProperty")) return (void *)fake_get;
    if (!strcmp(symbol, "LipcSetIntProperty")) return (void *)fake_set;
    assert(0);
    return NULL;
}

int async_dlclose(void *library)
{
    assert(library == &fake_library);
    pthread_mutex_lock(&mock_mutex);
    ++mock.library_closed;
    pthread_cond_broadcast(&mock_condition);
    pthread_mutex_unlock(&mock_mutex);
    return 0;
}

static FrontlightAsyncResult wait_for_result(FrontlightAsync *worker, unsigned token)
{
    FrontlightAsyncResult result;
    const struct timespec interval = {0, 1000000};
    for (size_t attempt = 0; attempt < 5000; ++attempt) {
        if (frontlight_async_poll(worker, &result)) {
            assert(result.token == token);
            return result;
        }
        nanosleep(&interval, NULL);
    }
    assert(!"frontlight result timed out");
    abort();
}

static void expect_final(FrontlightAsync *worker, unsigned token, int level)
{
    FrontlightAsyncResult result = wait_for_result(worker, token);
    assert(result.result == FRONTLIGHT_OK && result.actual == level);
    assert(!frontlight_async_poll(worker, &result));
}

static void close_worker(FrontlightAsync *worker)
{
    frontlight_async_free(worker);
    wait_for_counter(&mock.library_closed, 1);
}

static void test_coalesced_relative_steps(void)
{
    reset_mock(24);
    mock.block_read = 1;
    FrontlightAsync *worker = frontlight_async_new();
    assert(worker && frontlight_async_read(worker, 1));
    wait_for_counter(&mock.gate_entered, 1);

    /* Even a blocked getter allows all three UI inputs to queue promptly.
     * At the top boundary the two pluses saturate, then minus gives 23. */
    assert(frontlight_async_step(worker, 1, 2));
    assert(frontlight_async_step(worker, 1, 3));
    assert(frontlight_async_step(worker, -1, 4));
    release_gate();
    expect_final(worker, 4, 23);
    assert(mock.writes == 1 && mock.written[0] == 23 && mock.reads == 3);
    close_worker(worker);
}

static void test_absolute_target_supersedes_pending_steps(void)
{
    reset_mock(8);
    mock.block_read = 1;
    FrontlightAsync *worker = frontlight_async_new();
    assert(worker && frontlight_async_read(worker, 10));
    wait_for_counter(&mock.gate_entered, 1);

    assert(frontlight_async_step(worker, 1, 11));
    assert(frontlight_async_step(worker, 1, 12));
    assert(frontlight_async_set(worker, 5, 13));
    assert(frontlight_async_step(worker, -1, 14));
    assert(frontlight_async_read(worker, 15));
    assert(!frontlight_async_set(worker, 25, 16));
    assert(!frontlight_async_step(worker, 2, 17));
    release_gate();
    expect_final(worker, 15, 4);
    assert(mock.writes == 1 && mock.written[0] == 4);
    close_worker(worker);
}

static void test_long_step_burst_saturates_without_overflow(void)
{
    reset_mock(10);
    mock.block_read = 1;
    FrontlightAsync *worker = frontlight_async_new();
    assert(worker && frontlight_async_read(worker, 1));
    wait_for_counter(&mock.gate_entered, 1);

    for (unsigned token = 2; token < 102; ++token)
        assert(frontlight_async_step(worker, -1, token));
    assert(frontlight_async_step(worker, 1, 102));
    release_gate();
    expect_final(worker, 102, 1);
    assert(mock.writes == 1 && mock.written[0] == 1);
    close_worker(worker);
}

static void test_panel_close_retains_confirmed_writes(void)
{
    reset_mock(3);
    mock.block_read = 1;
    FrontlightAsync *worker = frontlight_async_new();
    assert(worker && frontlight_async_set(worker, 10, 20));
    wait_for_counter(&mock.gate_entered, 1);

    assert(frontlight_async_set(worker, 12, 21));
    frontlight_async_cancel(worker);
    /* Reopening waits for both the in-flight and latest pending write. */
    assert(frontlight_async_read(worker, 22));
    release_gate();
    expect_final(worker, 22, 12);
    assert(mock.writes == 2 && mock.written[0] == 10 && mock.written[1] == 12);

    assert(frontlight_async_set(worker, 14, 23));
    frontlight_async_cancel(worker);
    wait_for_counter(&mock.writes, 3);
    FrontlightAsyncResult ignored;
    assert(!frontlight_async_poll(worker, &ignored));
    assert(frontlight_async_read(worker, 24));
    expect_final(worker, 24, 14);
    close_worker(worker);
}

static void test_exit_during_blocked_pre_read(void)
{
    reset_mock(7);
    mock.block_read = 1;
    FrontlightAsync *worker = frontlight_async_new();
    assert(worker && frontlight_async_set(worker, 15, 30));
    wait_for_counter(&mock.gate_entered, 1);
    assert(frontlight_async_set(worker, 17, 31));

    /* This must return without waiting for the gate we release afterward. */
    frontlight_async_free(worker);
    release_gate();
    wait_for_counter(&mock.library_closed, 1);
    assert(mock.writes == 0);
}

static void test_exit_during_dispatched_write(void)
{
    reset_mock(7);
    mock.block_write = 1;
    FrontlightAsync *worker = frontlight_async_new();
    assert(worker && frontlight_async_set(worker, 15, 40));
    wait_for_counter(&mock.gate_entered, 1);
    assert(frontlight_async_set(worker, 17, 41));
    frontlight_async_free(worker);
    release_gate();
    wait_for_counter(&mock.library_closed, 1);
    /* The dispatched write may complete, but no readback or queued write
     * is needed once the process has stopped accepting UI results. */
    assert(mock.writes == 1 && mock.reads == 1 && mock.level == 15);
}

int main(void)
{
    test_coalesced_relative_steps();
    test_absolute_target_supersedes_pending_steps();
    test_long_step_burst_saturates_without_overflow();
    test_panel_close_retains_confirmed_writes();
    test_exit_during_blocked_pre_read();
    test_exit_during_dispatched_write();
    return 0;
}
