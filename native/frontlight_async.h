#ifndef WEREAD_FRONTLIGHT_ASYNC_H
#define WEREAD_FRONTLIGHT_ASYNC_H

#include "frontlight.h"

typedef struct FrontlightAsync FrontlightAsync;

typedef struct {
    unsigned token;
    FrontlightResult result;
    int actual;
} FrontlightAsyncResult;

FrontlightAsync *frontlight_async_new(void);

/* Only the most recent completion for this panel is published. The worker
 * serializes LIPC access and merges pending user-confirmed operations. */
int frontlight_async_read(FrontlightAsync *worker, unsigned token);
int frontlight_async_set(FrontlightAsync *worker, int target, unsigned token);
int frontlight_async_step(FrontlightAsync *worker, int delta, unsigned token);
int frontlight_async_poll(FrontlightAsync *worker, FrontlightAsyncResult *result);

/* Closing the panel discards its display results, not confirmed writes. A
 * subsequent read waits for those writes and reports the resulting level. */
void frontlight_async_cancel(FrontlightAsync *worker);

/* Quit without waiting for a stalled LIPC operation. No caller may access
 * worker afterward. Its private detached thread owns the eventual cleanup. */
void frontlight_async_free(FrontlightAsync *worker);

#endif
