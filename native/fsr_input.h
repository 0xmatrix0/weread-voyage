#ifndef WEREAD_FSR_INPUT_H
#define WEREAD_FSR_INPUT_H

typedef struct FsrInput FsrInput;

/* Direction is -1 for previous and +1 for next. Called on the GLib main loop. */
typedef void (*FsrInputTurn)(void *context, int direction);
typedef void (*FsrInputLogger)(void *context, const char *message);

FsrInput *fsr_input_new(FsrInputTurn turn, void *context);
/* Optional local diagnostics, with a fixed message lifetime per call. */
void fsr_input_set_logger(FsrInput *input, FsrInputLogger logger);

/* The host supplies current reading, focus, menu and power eligibility.
 * Returns whether the dedicated keypad is actually grabbed. */
int fsr_input_set_active(FsrInput *input, int active);
int fsr_input_is_active(const FsrInput *input);
/* In mapped mode, call for each known X11 key press and release. A held raw
 * press remains blocked until its corresponding system release arrives. */
int fsr_input_block_system_key(FsrInput *input, int direction, int pressed);
void fsr_input_free(FsrInput *input);

#endif
