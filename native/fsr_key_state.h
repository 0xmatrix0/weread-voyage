#ifndef WEREAD_FSR_KEY_STATE_H
#define WEREAD_FSR_KEY_STATE_H

/* The left and right pressure areas share these two Linux input codes. */
#define FSR_KEY_PREVIOUS 104
#define FSR_KEY_NEXT 109

typedef struct {
    int previous_held;
    int next_held;
    int desynchronized;
} FsrKeyState;

static inline void fsr_keys_reset(FsrKeyState *state, int previous, int next)
{
    state->previous_held = previous;
    state->next_held = next;
    state->desynchronized = 0;
}

static inline int fsr_keys_handle(FsrKeyState *state, unsigned code, int value)
{
    int *held;
    int direction;

    if (state->desynchronized)
        return 0;
    switch (code) {
    case FSR_KEY_PREVIOUS:
        held = &state->previous_held;
        direction = -1;
        break;
    case FSR_KEY_NEXT:
        held = &state->next_held;
        direction = 1;
        break;
    default:
        return 0;
    }
    switch (value) {
    case 0: /* release */
        *held = 0;
        break;
    case 1: /* press */
        if (!*held) {
            *held = 1;
            return direction;
        }
        break;
    case 2: /* auto-repeat, including a press already in progress */
        *held = 1;
        break;
    }
    return 0;
}

static inline unsigned fsr_keys_held_mask(const FsrKeyState *state)
{
    return (state->previous_held ? 1U : 0U) | (state->next_held ? 2U : 0U);
}

static inline int fsr_keys_block_system(unsigned *blocked, int direction,
                                        int pressed, int grabbed)
{
    unsigned bit;
    int block;

    if (direction != -1 && direction != 1)
        return 0;
    bit = direction == -1 ? 1U : 2U;
    block = grabbed || (*blocked & bit);
    if (!pressed)
        *blocked &= ~bit;
    return block;
}

#endif
