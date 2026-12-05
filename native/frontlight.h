#ifndef WEREAD_FRONTLIGHT_H
#define WEREAD_FRONTLIGHT_H

/* Kindle Voyage's stock logical frontlight range (0 is the minimum). */
#define FRONTLIGHT_MIN_LEVEL 0
#define FRONTLIGHT_MAX_LEVEL 24

typedef struct Frontlight Frontlight;

typedef enum {
    FRONTLIGHT_UNAVAILABLE = 0,
    FRONTLIGHT_OK = 1,
    FRONTLIGHT_DIFFERENT = 2
} FrontlightResult;

/* Allocation is independent of the optional LIPC library/service. */
Frontlight *frontlight_new(void);
void frontlight_free(Frontlight *light);

/* Only OK or DIFFERENT updates level, using a validated system-value read.
 * DIFFERENT means the requested write was rejected or the observed level
 * differed from the target. All operations use the current stock setting. */
FrontlightResult frontlight_read(Frontlight *light, int *level);
FrontlightResult frontlight_set(Frontlight *light, int target, int *level);
FrontlightResult frontlight_step(Frontlight *light, int delta, int *level);

#endif
