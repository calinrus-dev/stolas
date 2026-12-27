#ifndef STOLAS_XKBCOMMON_H
#define STOLAS_XKBCOMMON_H

/*
 * Keyboard layout of the compositor through libxkbcommon.so.0 (dlopen, no headers of its own), private to stolas_wayland.c.
 */
#include "stolas_abi.h"
#include <dlfcn.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

/* Functions have the name that the library gives them after xkb_, and its opaque types are void. */
typedef struct StolasXkbcommon {
    void*    lib;
    void*    context;
    void*    state; /* NULL before the first keymap and without the library */
    void*    (*context_new)(uint32_t flags);
    void     (*context_unref)(void* context);
    void*    (*keymap_new_from_buffer)(void* context, const char* text, size_t length, uint32_t format, uint32_t flags);
    void     (*keymap_unref)(void* keymap);
    void*    (*state_new)(void* keymap);
    void     (*state_unref)(void* state);
    uint32_t (*state_update_mask)(void* state, uint32_t held_mods, uint32_t latched_mods, uint32_t locked_mods,
                                  uint32_t held_layout, uint32_t latched_layout, uint32_t locked_layout);
    uint32_t (*state_key_get_one_sym)(void* state, uint32_t keycode);
} StolasXkbcommon;

static void xkbcommon_open(StolasXkbcommon* x) {
    x->lib = dlopen("libxkbcommon.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!x->lib) return;
#define LOAD_XKB_SYM(name) \
    do { void* _s = dlsym(x->lib, "xkb_" #name); memcpy(&x->name, &_s, sizeof(x->name)); } while (0)
    LOAD_XKB_SYM(context_new);
    LOAD_XKB_SYM(context_unref);
    LOAD_XKB_SYM(keymap_new_from_buffer);
    LOAD_XKB_SYM(keymap_unref);
    LOAD_XKB_SYM(state_new);
    LOAD_XKB_SYM(state_unref);
    LOAD_XKB_SYM(state_update_mask);
    LOAD_XKB_SYM(state_key_get_one_sym);
#undef LOAD_XKB_SYM
    if (x->context_new && x->context_unref && x->keymap_new_from_buffer && x->keymap_unref &&
        x->state_new && x->state_unref && x->state_update_mask && x->state_key_get_one_sym) {
        x->context = x->context_new(1u /* NO_DEFAULT_INCLUDES: a keymap from the compositor is complete */);
    }
}

/* Takes the keymap that a wl_keyboard sends, and its descriptor with it. */
static void xkbcommon_set_keymap(StolasXkbcommon* x, uint32_t format, int32_t fd, uint32_t size) {
    if (x->state) x->state_unref(x->state);
    x->state = NULL;
    if (x->context && format == 1u /* XKB_V1 */ && size > 1u) {
        void* text = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (text != MAP_FAILED) {
            void* keymap = x->keymap_new_from_buffer(x->context, (const char*)text, size - 1u /* The last byte is 0 */, 1u /* TEXT_V1 */, 0u);
            if (keymap) {
                x->state = x->state_new(keymap);
                x->keymap_unref(keymap);
            }
            munmap(text, size);
        }
    }
    close(fd);
}

static void xkbcommon_close(StolasXkbcommon* x) {
    if (x->state)   x->state_unref(x->state);
    if (x->context) x->context_unref(x->context);
    if (x->lib)     dlclose(x->lib);
}

#endif /* STOLAS_XKBCOMMON_H */
