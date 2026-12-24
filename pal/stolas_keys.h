#ifndef STOLAS_KEYS_H
#define STOLAS_KEYS_H

/*
 * Shared Linux evdev keycode -> cross-platform STOLAS_KEY_* and ASCII text
 * translation used by both Wayland (evdev) and XCB (evdev + 8) backends.
 */

#include "stolas_abi.h"

static inline uint32_t stolas_evdev_to_key(uint32_t evdev) {
    switch (evdev) {
        case 1u:   return STOLAS_KEY_ESC;
        case 2u:   return '1';
        case 3u:   return '2';
        case 4u:   return '3';
        case 5u:   return '4';
        case 6u:   return '5';
        case 7u:   return '6';
        case 8u:   return '7';
        case 9u:   return '8';
        case 10u:  return '9';
        case 11u:  return '0';
        case 14u:  return STOLAS_KEY_BACKSPACE;
        case 15u:  return STOLAS_KEY_TAB;
        case 16u:  return 'Q';
        case 17u:  return 'W';
        case 18u:  return 'E';
        case 19u:  return 'R';
        case 20u:  return 'T';
        case 21u:  return 'Y';
        case 22u:  return 'U';
        case 23u:  return 'I';
        case 24u:  return 'O';
        case 25u:  return 'P';
        case 28u:  return STOLAS_KEY_ENTER;
        case 30u:  return 'A';
        case 31u:  return 'S';
        case 32u:  return 'D';
        case 33u:  return 'F';
        case 34u:  return 'G';
        case 35u:  return 'H';
        case 36u:  return 'J';
        case 37u:  return 'K';
        case 38u:  return 'L';
        case 41u:  return '`';
        case 44u:  return 'Z';
        case 45u:  return 'X';
        case 46u:  return 'C';
        case 47u:  return 'V';
        case 48u:  return 'B';
        case 49u:  return 'N';
        case 50u:  return 'M';
        case 57u:  return STOLAS_KEY_SPACE;
        case 59u:  return STOLAS_KEY_F1;
        case 63u:  return STOLAS_KEY_F5;
        case 87u:  return STOLAS_KEY_F11;
        case 88u:  return STOLAS_KEY_F12;
        case 96u:  return STOLAS_KEY_ENTER;
        case 102u: return STOLAS_KEY_HOME;
        case 103u: return STOLAS_KEY_UP;
        case 105u: return STOLAS_KEY_LEFT;
        case 106u: return STOLAS_KEY_RIGHT;
        case 107u: return STOLAS_KEY_END;
        case 108u: return STOLAS_KEY_DOWN;
        case 111u: return STOLAS_KEY_DELETE;
        default:   return STOLAS_KEY_NONE;
    }
}

static inline uint32_t stolas_evdev_to_ascii(uint32_t evdev, uint32_t shift) {
    static const char* const dig_lo = "1234567890-=";
    static const char* const dig_hi = "!@#$%^&*()_+";
    if (evdev >= 2u && evdev <= 13u) {
        return (uint32_t)(shift ? dig_hi[evdev - 2u] : dig_lo[evdev - 2u]);
    }
    const uint32_t k = stolas_evdev_to_key(evdev);
    if (k >= 'A' && k <= 'Z') {
        return shift ? k : (k + 32u);
    }
    switch (evdev) {
        case 26u: return shift ? '{' : '[';
        case 27u: return shift ? '}' : ']';
        case 39u: return shift ? ':' : ';';
        case 40u: return shift ? '"' : '\'';
        case 41u: return shift ? '~' : '`';
        case 43u: return shift ? '|' : '\\';
        case 51u: return shift ? '<' : ',';
        case 52u: return shift ? '>' : '.';
        case 53u: return shift ? '?' : '/';
        case 57u: return ' ';
        case 74u: return '-';
        case 78u: return '+';
        case 83u: return '.';
        default:  return 0u;
    }
}

static inline uint32_t stolas_evdev_mod_bit(uint32_t ev) {
    if (ev == 42u || ev == 54u) return STOLAS_MOD_SHIFT;
    if (ev == 29u || ev == 97u) return STOLAS_MOD_CTRL;
    if (ev == 56u || ev == 100u) return STOLAS_MOD_ALT;
    return 0u;
}

#endif /* STOLAS_KEYS_H */
