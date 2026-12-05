#ifndef WEREAD_FRONTLIGHT_INTERNAL_H
#define WEREAD_FRONTLIGHT_INTERNAL_H

#include "frontlight.h"

typedef int (*FrontlightProceed)(void *context);

/* Apply a bounded group of relative steps to a fresh system reading. A
 * constant range is an absolute target. The optional guard may abort an
 * operation before its write is dispatched or before its readback. */
FrontlightResult frontlight_apply_plan(Frontlight *light, int offset, int lower,
                                       int upper, int *level,
                                       FrontlightProceed proceed, void *context);

#endif
