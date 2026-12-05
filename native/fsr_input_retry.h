#ifndef WEREAD_FSR_INPUT_RETRY_H
#define WEREAD_FSR_INPUT_RETRY_H

#include <time.h>

#define FSR_RETRY_SECONDS 5

typedef struct {
    int attempted;
    time_t last_attempt;
} FsrInputRetry;

static inline int fsr_retry_due(FsrInputRetry *retry, time_t now)
{
    if (retry->attempted &&
        (now == (time_t)-1 ||
         (retry->last_attempt != (time_t)-1 && now >= retry->last_attempt &&
          difftime(now, retry->last_attempt) < FSR_RETRY_SECONDS)))
        return 0;

    retry->attempted = 1;
    retry->last_attempt = now;
    return 1;
}

#endif
