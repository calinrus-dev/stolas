#if defined(__linux__) && !defined(_GNU_SOURCE)
  #define _GNU_SOURCE
#endif

#include "stolas_gamepad.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define STOLAS_PAD_AXIS_EPS 0.004f

float stolas_pad_normalize_stick(int32_t raw, int32_t min_val, int32_t max_val, float deadzone) {
    if (max_val <= min_val) return 0.0f;
    const double mid = 0.5 * ((double)min_val + (double)max_val);
    const double half = 0.5 * ((double)max_val - (double)min_val);
    double v = ((double)raw - mid) / half;
    if (v > 1.0) v = 1.0;
    else if (v < -1.0) v = -1.0;
    const double dz = (deadzone < 0.0f) ? 0.0 : ((deadzone >= 0.95f) ? 0.95 : (double)deadzone);
    const double av = fabs(v);
    if (av <= dz) return 0.0f;
    const double scaled = (av - dz) / (1.0 - dz);
    return (float)((v < 0.0) ? -scaled : scaled);
}

float stolas_pad_normalize_trigger(int32_t raw, int32_t min_val, int32_t max_val, float deadzone) {
    if (max_val <= min_val) return 0.0f;
    double v = ((double)raw - (double)min_val) / ((double)max_val - (double)min_val);
    if (v < 0.0) v = 0.0;
    else if (v > 1.0) v = 1.0;
    const double dz = (deadzone < 0.0f) ? 0.0 : ((deadzone >= 0.95f) ? 0.95 : (double)deadzone);
    if (v <= dz) return 0.0f;
    return (float)((v - dz) / (1.0 - dz));
}

static void push_pad_event(
    StolasInputEvent* out_events,
    uint32_t          max_events,
    uint32_t*         io_count,
    uint32_t          kind,
    uint32_t          code,
    float             x,
    float             y
) {
    if (*io_count >= max_events) return;
    StolasInputEvent* e = &out_events[(*io_count)++];
    e->kind = kind;
    e->code = code;
    e->x    = x;
    e->y    = y;
}

uint32_t stolas_pad_diff_state(
    uint32_t              pad_index,
    StolasPadState*       prev_state,
    const StolasPadState* next_state,
    StolasInputEvent*     out_events,
    uint32_t              max_events
) {
    if (!prev_state || !next_state || !out_events || max_events == 0u) return 0u;
    uint32_t count = 0u;
    const float pf = (float)pad_index;

    if (prev_state->connected != next_state->connected) {
        push_pad_event(out_events, max_events, &count, STOLAS_EVENT_GAMEPAD_CONN,
                       pad_index, next_state->connected ? 1.0f : 0.0f, 0.0f);
        if (!next_state->connected) {
            for (uint32_t b = 0u; b < STOLAS_PAD_BTN_COUNT; ++b) {
                if ((prev_state->buttons & (1u << b)) != 0u) {
                    push_pad_event(out_events, max_events, &count, STOLAS_EVENT_GAMEPAD_BTN, b, 0.0f, pf);
                }
            }
            for (uint32_t a = 0u; a < STOLAS_PAD_AXIS_COUNT; ++a) {
                if (fabsf(prev_state->axes[a]) > STOLAS_PAD_AXIS_EPS) {
                    push_pad_event(out_events, max_events, &count, STOLAS_EVENT_GAMEPAD_AXIS, a, 0.0f, pf);
                }
            }
            memset(prev_state, 0, sizeof(*prev_state));
            return count;
        }
        prev_state->connected = next_state->connected;
    }

    if (!next_state->connected) return count;

    const uint32_t changed = prev_state->buttons ^ next_state->buttons;
    for (uint32_t b = 0u; b < STOLAS_PAD_BTN_COUNT; ++b) {
        const uint32_t bit = 1u << b;
        if ((changed & bit) != 0u) {
            const float pressed = ((next_state->buttons & bit) != 0u) ? 1.0f : 0.0f;
            push_pad_event(out_events, max_events, &count, STOLAS_EVENT_GAMEPAD_BTN, b, pressed, pf);
        }
    }
    prev_state->buttons = next_state->buttons;

    for (uint32_t a = 0u; a < STOLAS_PAD_AXIS_COUNT; ++a) {
        const float nv = next_state->axes[a];
        if (fabsf(nv - prev_state->axes[a]) > STOLAS_PAD_AXIS_EPS || (nv == 0.0f && prev_state->axes[a] != 0.0f)) {
            push_pad_event(out_events, max_events, &count, STOLAS_EVENT_GAMEPAD_AXIS, a, nv, pf);
            prev_state->axes[a] = nv;
        }
    }
    return count;
}

#if defined(__linux__) && !defined(__ANDROID__)

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

typedef struct LinuxPadSlot {
    int            fd;
    char           dev_name[32];
    StolasPadState live;
    StolasPadState prev;
    struct input_absinfo abs_info[6];
    uint8_t        has_abs[6];
} LinuxPadSlot;

struct StolasGamepadHost {
    LinuxPadSlot slots[STOLAS_PAD_MAX_COUNT];
    uint32_t     scan_ticks;
};

static int map_evdev_pad_btn(uint16_t code, uint32_t* out_btn) {
    switch (code) {
        case BTN_SOUTH:      *out_btn = STOLAS_PAD_BTN_A; return 1;
        case BTN_EAST:       *out_btn = STOLAS_PAD_BTN_B; return 1;
        case BTN_NORTH:      *out_btn = STOLAS_PAD_BTN_X; return 1;
        case BTN_WEST:       *out_btn = STOLAS_PAD_BTN_Y; return 1;
        case BTN_TL:         *out_btn = STOLAS_PAD_BTN_LB; return 1;
        case BTN_TR:         *out_btn = STOLAS_PAD_BTN_RB; return 1;
        case BTN_SELECT:     *out_btn = STOLAS_PAD_BTN_BACK; return 1;
        case BTN_START:      *out_btn = STOLAS_PAD_BTN_START; return 1;
        case BTN_MODE:       *out_btn = STOLAS_PAD_BTN_GUIDE; return 1;
        case BTN_THUMBL:     *out_btn = STOLAS_PAD_BTN_LS; return 1;
        case BTN_THUMBR:     *out_btn = STOLAS_PAD_BTN_RS; return 1;
        case BTN_DPAD_UP:    *out_btn = STOLAS_PAD_BTN_UP; return 1;
        case BTN_DPAD_DOWN:  *out_btn = STOLAS_PAD_BTN_DOWN; return 1;
        case BTN_DPAD_LEFT:  *out_btn = STOLAS_PAD_BTN_LEFT; return 1;
        case BTN_DPAD_RIGHT: *out_btn = STOLAS_PAD_BTN_RIGHT; return 1;
        default: return 0;
    }
}

static int evdev_is_gamepad(int fd) {
    unsigned long keys[(KEY_MAX + 8 * sizeof(unsigned long)) / (8 * sizeof(unsigned long))];
    memset(keys, 0, sizeof(keys));
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0) return 0;
    const unsigned long word_idx = BTN_SOUTH / (8u * sizeof(unsigned long));
    const unsigned long bit_idx  = BTN_SOUTH % (8u * sizeof(unsigned long));
    return ((keys[word_idx] >> bit_idx) & 1UL) != 0UL;
}

static void linux_pad_scan(StolasGamepadHost* h) {
    DIR* dir = opendir("/dev/input");
    if (!dir) return;
    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strncmp(ent->d_name, "event", 5u) != 0) continue;
        int already_open = 0;
        uint32_t free_idx = STOLAS_PAD_MAX_COUNT;
        for (uint32_t i = 0u; i < STOLAS_PAD_MAX_COUNT; ++i) {
            if (h->slots[i].fd >= 0) {
                if (strcmp(h->slots[i].dev_name, ent->d_name) == 0) {
                    already_open = 1;
                    break;
                }
            } else if (free_idx >= STOLAS_PAD_MAX_COUNT) {
                free_idx = i;
            }
        }
        if (already_open || free_idx >= STOLAS_PAD_MAX_COUNT) continue;
        char path[280];
        (void)snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        if (!evdev_is_gamepad(fd)) { close(fd); continue; }
        LinuxPadSlot* s = &h->slots[free_idx];
        memset(s, 0, sizeof(*s));
        s->fd = fd;
        (void)snprintf(s->dev_name, sizeof(s->dev_name), "%.31s", ent->d_name);
        s->live.connected = 1u;
        const uint16_t abs_codes[6] = { ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ };
        for (uint32_t a = 0u; a < 6u; ++a) {
            if (ioctl(fd, EVIOCGABS(abs_codes[a]), &s->abs_info[a]) == 0) s->has_abs[a] = 1u;
        }
    }
    closedir(dir);
}

StolasGamepadHost* stolas_gamepad_create(void) {
    StolasGamepadHost* h = (StolasGamepadHost*)calloc(1u, sizeof(StolasGamepadHost));
    if (!h) return NULL;
    for (uint32_t i = 0u; i < STOLAS_PAD_MAX_COUNT; ++i) h->slots[i].fd = -1;
    linux_pad_scan(h);
    return h;
}

void stolas_gamepad_destroy(StolasGamepadHost* host) {
    if (!host) return;
    for (uint32_t i = 0u; i < STOLAS_PAD_MAX_COUNT; ++i) {
        if (host->slots[i].fd >= 0) close(host->slots[i].fd);
    }
    free(host);
}

uint32_t stolas_gamepad_poll(StolasGamepadHost* host, StolasInputEvent* out_events, uint32_t max_events) {
    if (!host || !out_events || max_events == 0u) return 0u;
    if ((++host->scan_ticks % 120u) == 0u) linux_pad_scan(host);
    uint32_t total = 0u;
    for (uint32_t i = 0u; i < STOLAS_PAD_MAX_COUNT && total < max_events; ++i) {
        LinuxPadSlot* s = &host->slots[i];
        if (s->fd >= 0) {
            struct input_event evs[16];
            for (;;) {
                ssize_t n = read(s->fd, evs, sizeof(evs));
                if (n < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                    close(s->fd);
                    s->fd = -1;
                    s->dev_name[0] = '\0';
                    memset(&s->live, 0, sizeof(s->live));
                    break;
                }
                if (n == 0) break;
                const size_t cnt = (size_t)n / sizeof(evs[0]);
                for (size_t k = 0u; k < cnt; ++k) {
                    if (evs[k].type == EV_KEY) {
                        uint32_t btn = 0u;
                        if (map_evdev_pad_btn(evs[k].code, &btn)) {
                            if (evs[k].value) s->live.buttons |= (1u << btn);
                            else s->live.buttons &= ~(1u << btn);
                        }
                    } else if (evs[k].type == EV_ABS) {
                        int a = -1;
                        int is_trig = 0;
                        switch (evs[k].code) {
                            case ABS_X:  a = (int)STOLAS_PAD_AXIS_LX; break;
                            case ABS_Y:  a = (int)STOLAS_PAD_AXIS_LY; break;
                            case ABS_RX: a = (int)STOLAS_PAD_AXIS_RX; break;
                            case ABS_RY: a = (int)STOLAS_PAD_AXIS_RY; break;
                            case ABS_Z:  a = (int)STOLAS_PAD_AXIS_LT; is_trig = 1; break;
                            case ABS_RZ: a = (int)STOLAS_PAD_AXIS_RT; is_trig = 1; break;
                            case ABS_HAT0X:
                                s->live.buttons &= ~((1u << STOLAS_PAD_BTN_LEFT) | (1u << STOLAS_PAD_BTN_RIGHT));
                                if (evs[k].value < 0) s->live.buttons |= (1u << STOLAS_PAD_BTN_LEFT);
                                else if (evs[k].value > 0) s->live.buttons |= (1u << STOLAS_PAD_BTN_RIGHT);
                                break;
                            case ABS_HAT0Y:
                                s->live.buttons &= ~((1u << STOLAS_PAD_BTN_UP) | (1u << STOLAS_PAD_BTN_DOWN));
                                if (evs[k].value < 0) s->live.buttons |= (1u << STOLAS_PAD_BTN_UP);
                                else if (evs[k].value > 0) s->live.buttons |= (1u << STOLAS_PAD_BTN_DOWN);
                                break;
                            default: break;
                        }
                        if (a >= 0 && s->has_abs[a]) {
                            s->live.axes[a] = is_trig
                                ? stolas_pad_normalize_trigger(evs[k].value, s->abs_info[a].minimum, s->abs_info[a].maximum, 0.05f)
                                : stolas_pad_normalize_stick(evs[k].value, s->abs_info[a].minimum, s->abs_info[a].maximum, 0.12f);
                        }
                    }
                }
            }
        }
        total += stolas_pad_diff_state(i, &s->prev, &s->live, out_events + total, max_events - total);
    }
    return total;
}

#elif defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

typedef struct StolasXInputGamepad {
    WORD  wButtons;
    BYTE  bLeftTrigger;
    BYTE  bRightTrigger;
    SHORT sThumbLX;
    SHORT sThumbLY;
    SHORT sThumbRX;
    SHORT sThumbRY;
} StolasXInputGamepad;

typedef struct StolasXInputState {
    DWORD               dwPacketNumber;
    StolasXInputGamepad Gamepad;
} StolasXInputState;

typedef DWORD (WINAPI *PFN_XInputGetState)(DWORD dwUserIndex, StolasXInputState* pState);

struct StolasGamepadHost {
    HMODULE            lib;
    PFN_XInputGetState get_state;
    StolasPadState     prev[STOLAS_PAD_MAX_COUNT];
    uint32_t           probe_ticks;
};

StolasGamepadHost* stolas_gamepad_create(void) {
    StolasGamepadHost* h = (StolasGamepadHost*)calloc(1u, sizeof(StolasGamepadHost));
    if (!h) return NULL;
    h->lib = LoadLibraryA("xinput1_4.dll");
    if (!h->lib) h->lib = LoadLibraryA("xinput9_1_0.dll");
    if (h->lib) {
        FARPROC proc = GetProcAddress(h->lib, "XInputGetState");
        memcpy(&h->get_state, &proc, sizeof(h->get_state));
    }
    return h;
}

void stolas_gamepad_destroy(StolasGamepadHost* host) {
    if (!host) return;
    if (host->lib) FreeLibrary(host->lib);
    free(host);
}

uint32_t stolas_gamepad_poll(StolasGamepadHost* host, StolasInputEvent* out_events, uint32_t max_events) {
    if (!host || !host->get_state || !out_events || max_events == 0u) return 0u;
    const uint32_t tick = host->probe_ticks++;
    const int probe_disconnected = (tick % 120u) == 0u;
    uint32_t total = 0u;
    for (DWORD i = 0u; i < STOLAS_PAD_MAX_COUNT && total < max_events; ++i) {
        if (!host->prev[i].connected && !probe_disconnected) continue;
        StolasPadState next;
        memset(&next, 0, sizeof(next));
        StolasXInputState xs;
        memset(&xs, 0, sizeof(xs));
        if (host->get_state(i, &xs) == ERROR_SUCCESS) {
            const WORD b = xs.Gamepad.wButtons;
            next.connected = 1u;
            if (b & 0x1000u) next.buttons |= (1u << STOLAS_PAD_BTN_A);
            if (b & 0x2000u) next.buttons |= (1u << STOLAS_PAD_BTN_B);
            if (b & 0x4000u) next.buttons |= (1u << STOLAS_PAD_BTN_X);
            if (b & 0x8000u) next.buttons |= (1u << STOLAS_PAD_BTN_Y);
            if (b & 0x0100u) next.buttons |= (1u << STOLAS_PAD_BTN_LB);
            if (b & 0x0200u) next.buttons |= (1u << STOLAS_PAD_BTN_RB);
            if (b & 0x0020u) next.buttons |= (1u << STOLAS_PAD_BTN_BACK);
            if (b & 0x0010u) next.buttons |= (1u << STOLAS_PAD_BTN_START);
            if (b & 0x0040u) next.buttons |= (1u << STOLAS_PAD_BTN_LS);
            if (b & 0x0080u) next.buttons |= (1u << STOLAS_PAD_BTN_RS);
            if (b & 0x0001u) next.buttons |= (1u << STOLAS_PAD_BTN_UP);
            if (b & 0x0002u) next.buttons |= (1u << STOLAS_PAD_BTN_DOWN);
            if (b & 0x0004u) next.buttons |= (1u << STOLAS_PAD_BTN_LEFT);
            if (b & 0x0008u) next.buttons |= (1u << STOLAS_PAD_BTN_RIGHT);
            next.axes[STOLAS_PAD_AXIS_LX] = stolas_pad_normalize_stick(xs.Gamepad.sThumbLX, -32768, 32767, 0.15f);
            next.axes[STOLAS_PAD_AXIS_LY] = -stolas_pad_normalize_stick(xs.Gamepad.sThumbLY, -32768, 32767, 0.15f);
            next.axes[STOLAS_PAD_AXIS_RX] = stolas_pad_normalize_stick(xs.Gamepad.sThumbRX, -32768, 32767, 0.15f);
            next.axes[STOLAS_PAD_AXIS_RY] = -stolas_pad_normalize_stick(xs.Gamepad.sThumbRY, -32768, 32767, 0.15f);
            next.axes[STOLAS_PAD_AXIS_LT] = stolas_pad_normalize_trigger(xs.Gamepad.bLeftTrigger, 0, 255, 0.05f);
            next.axes[STOLAS_PAD_AXIS_RT] = stolas_pad_normalize_trigger(xs.Gamepad.bRightTrigger, 0, 255, 0.05f);
        }
        total += stolas_pad_diff_state((uint32_t)i, &host->prev[i], &next, out_events + total, max_events - total);
    }
    return total;
}

#else

struct StolasGamepadHost {
    uint32_t unused;
};

StolasGamepadHost* stolas_gamepad_create(void) {
    return (StolasGamepadHost*)calloc(1u, sizeof(StolasGamepadHost));
}

void stolas_gamepad_destroy(StolasGamepadHost* host) {
    free(host);
}

uint32_t stolas_gamepad_poll(StolasGamepadHost* host, StolasInputEvent* out_events, uint32_t max_events) {
    (void)host; (void)out_events; (void)max_events;
    return 0u;
}

#endif
