#ifndef STOLAS_GAMEPAD_H
#define STOLAS_GAMEPAD_H

#include "stolas_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct StolasPadState {
    uint32_t connected;
    uint32_t buttons; /* bitmask indexed by STOLAS_PAD_BTN_* */
    float    axes[STOLAS_PAD_AXIS_COUNT];
} StolasPadState;

typedef struct StolasGamepadHost StolasGamepadHost;

/* Pure normalization and diff helpers (portable, unit-tested without hardware). */
float    stolas_pad_normalize_stick(int32_t raw, int32_t min_val, int32_t max_val, float deadzone);
float    stolas_pad_normalize_trigger(int32_t raw, int32_t min_val, int32_t max_val, float deadzone);
/* prev_state only advances past the events written, so a change that does not fit stays pending. */
uint32_t stolas_pad_diff_state(
    uint32_t              pad_index,
    StolasPadState*       prev_state,
    const StolasPadState* next_state,
    StolasInputEvent*     out_events,
    uint32_t              max_events
);

/*
 * Creates a non-blocking cross-platform gamepad poller (Linux evdev, Windows XInput). Each poll returns the
 * number of events written. Changes that did not fit in out_events come first in the next poll.
 */
StolasGamepadHost* stolas_gamepad_create(void);
void               stolas_gamepad_destroy(StolasGamepadHost* host);
uint32_t           stolas_gamepad_poll(StolasGamepadHost* host, StolasInputEvent* out_events, uint32_t max_events);

#ifdef __cplusplus
}
#endif

#endif /* STOLAS_GAMEPAD_H */
