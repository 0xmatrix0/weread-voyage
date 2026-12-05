#define _POSIX_C_SOURCE 200809L
#include "frontlight_async.h"
#include "frontlight_internal.h"

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct {
    int change;
    int offset;
    int lower;
    int upper;
    unsigned token;
    uint64_t generation;
    uint64_t serial;
} Job;

struct FrontlightAsync {
    pthread_mutex_t mutex;
    pthread_cond_t condition;
    int stopping;
    int pending;
    Job job;
    int result_ready;
    FrontlightAsyncResult result;
    uint64_t generation;
    uint64_t serial;
};

static int bound_level(int level)
{
    if (level < FRONTLIGHT_MIN_LEVEL) return FRONTLIGHT_MIN_LEVEL;
    if (level > FRONTLIGHT_MAX_LEVEL) return FRONTLIGHT_MAX_LEVEL;
    return level;
}

static int may_continue(void *context)
{
    FrontlightAsync *worker = context;
    int active;
    pthread_mutex_lock(&worker->mutex);
    active = !worker->stopping;
    pthread_mutex_unlock(&worker->mutex);
    return active;
}

static void *run_worker(void *context)
{
    FrontlightAsync *worker = context;
    Frontlight *light = frontlight_new();

    pthread_mutex_lock(&worker->mutex);
    for (;;) {
        while (!worker->stopping && !worker->pending)
            pthread_cond_wait(&worker->condition, &worker->mutex);
        if (worker->stopping) break;

        Job job = worker->job;
        worker->pending = 0;
        pthread_mutex_unlock(&worker->mutex);

        FrontlightAsyncResult response = {job.token, FRONTLIGHT_UNAVAILABLE, -1};
        if (job.change) {
            response.result = frontlight_apply_plan(light, job.offset, job.lower, job.upper,
                                                    &response.actual, may_continue, worker);
        } else if (may_continue(worker)) {
            response.result = frontlight_read(light, &response.actual);
        }

        pthread_mutex_lock(&worker->mutex);
        if (!worker->stopping && job.generation == worker->generation &&
            job.serial == worker->serial) {
            worker->result = response;
            worker->result_ready = 1;
        }
    }
    pthread_mutex_unlock(&worker->mutex);

    frontlight_free(light);
    pthread_cond_destroy(&worker->condition);
    pthread_mutex_destroy(&worker->mutex);
    free(worker);
    return NULL;
}

FrontlightAsync *frontlight_async_new(void)
{
    FrontlightAsync *worker = calloc(1, sizeof(*worker));
    pthread_t thread;
    pthread_attr_t attributes;

    if (!worker) return NULL;
    if (pthread_mutex_init(&worker->mutex, NULL) != 0) goto failed_mutex;
    if (pthread_cond_init(&worker->condition, NULL) != 0) goto failed_condition;
    if (pthread_attr_init(&attributes) != 0) goto failed_attributes;
    if (pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED) != 0 ||
        pthread_create(&thread, &attributes, run_worker, worker) != 0) {
        pthread_attr_destroy(&attributes);
        goto failed_attributes;
    }
    pthread_attr_destroy(&attributes);
    return worker;

failed_attributes:
    pthread_cond_destroy(&worker->condition);
failed_condition:
    pthread_mutex_destroy(&worker->mutex);
failed_mutex:
    free(worker);
    return NULL;
}

static int begin_request(FrontlightAsync *worker)
{
    if (!worker) return 0;
    pthread_mutex_lock(&worker->mutex);
    if (worker->stopping) {
        pthread_mutex_unlock(&worker->mutex);
        return 0;
    }
    if (!worker->pending) {
        worker->job.change = 0;
        worker->job.offset = 0;
        worker->job.lower = FRONTLIGHT_MIN_LEVEL;
        worker->job.upper = FRONTLIGHT_MAX_LEVEL;
    }
    return 1;
}

static int finish_request(FrontlightAsync *worker, unsigned token)
{
    worker->job.token = token;
    worker->job.generation = worker->generation;
    worker->job.serial = ++worker->serial;
    worker->pending = 1;
    worker->result_ready = 0;
    pthread_cond_signal(&worker->condition);
    pthread_mutex_unlock(&worker->mutex);
    return 1;
}

int frontlight_async_read(FrontlightAsync *worker, unsigned token)
{
    if (!begin_request(worker)) return 0;
    /* An existing pending write already includes a fresh read and a
     * readback. Its final observed value also answers this new read. */
    return finish_request(worker, token);
}

int frontlight_async_set(FrontlightAsync *worker, int target, unsigned token)
{
    if (target != bound_level(target) || !begin_request(worker)) return 0;
    worker->job.change = 1;
    worker->job.offset = 0;
    worker->job.lower = target;
    worker->job.upper = target;
    return finish_request(worker, token);
}

int frontlight_async_step(FrontlightAsync *worker, int delta, unsigned token)
{
    if ((delta != -1 && delta != 1) || !begin_request(worker)) return 0;

    /* Composition of bounded +/- operations is clamp(current + offset,
     * lower, upper). It preserves mixed-direction behavior at both limits,
     * even when the actual brightness changed since the UI last read it. */
    worker->job.change = 1;
    worker->job.lower = bound_level(worker->job.lower + delta);
    worker->job.upper = bound_level(worker->job.upper + delta);
    worker->job.offset = worker->job.lower == worker->job.upper ? 0 :
                         worker->job.offset + delta;
    return finish_request(worker, token);
}

int frontlight_async_poll(FrontlightAsync *worker, FrontlightAsyncResult *result)
{
    if (!worker || !result) return 0;
    pthread_mutex_lock(&worker->mutex);
    int ready = worker->result_ready;
    if (ready) {
        *result = worker->result;
        worker->result_ready = 0;
    }
    pthread_mutex_unlock(&worker->mutex);
    return ready;
}

void frontlight_async_cancel(FrontlightAsync *worker)
{
    if (!worker) return;
    pthread_mutex_lock(&worker->mutex);
    ++worker->generation;
    worker->result_ready = 0;
    if (worker->pending && !worker->job.change)
        worker->pending = 0;
    pthread_mutex_unlock(&worker->mutex);
}

void frontlight_async_free(FrontlightAsync *worker)
{
    if (!worker) return;
    pthread_mutex_lock(&worker->mutex);
    worker->stopping = 1;
    worker->pending = 0;
    worker->result_ready = 0;
    pthread_cond_signal(&worker->condition);
    pthread_mutex_unlock(&worker->mutex);
}
