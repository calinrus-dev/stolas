#ifndef STOLAS_POINTER_H
#define STOLAS_POINTER_H

/*
 * Relative motion queue shared by the Wayland, XCB and macOS backends. Hosts with a window of their own can feed it too,
 * for example with the motion of WM_INPUT on Windows.
 */

#include "stolas_abi.h"

/* Appends captured motion and returns the new event count. Consecutive motion is summed into one event, because an
 * 8000 Hz mouse sends more events per frame than hosts have room for and dropping a delta loses distance. */
static inline uint32_t stolas_push_delta(
    StolasInputEvent* events, uint32_t count, uint32_t capacity, float dx, float dy
) {
    if (dx == 0.0f && dy == 0.0f) return count;
    if (count > 0u && events[count - 1u].kind == STOLAS_EVENT_POINTER_DELTA) {
        events[count - 1u].x += dx;
        events[count - 1u].y += dy;
        return count;
    }
    if (count < capacity) {
        events[count++] = (StolasInputEvent){ STOLAS_EVENT_POINTER_DELTA, 0u, dx, dy };
    }
    return count;
}

#endif /* STOLAS_POINTER_H */
