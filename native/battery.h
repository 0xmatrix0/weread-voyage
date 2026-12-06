#ifndef WEREAD_BATTERY_H
#define WEREAD_BATTERY_H

/* Read the Voyage's cached fuel-gauge percentage. Returns 1 for a verified
 * value in [0,100], or 0 without changing *percent when unavailable. */
int battery_read_percent(int *percent);

#endif
