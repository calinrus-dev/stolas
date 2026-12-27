#ifndef STOLAS_KEYS_H
#define STOLAS_KEYS_H

/*
 * Shared Linux evdev keycode -> cross-platform STOLAS_KEY_* and ASCII text
 * translation used by both Wayland (evdev) and XCB (evdev + 8) backends,
 * and Latin-1 text from the keysyms that the layout of the user gives them.
 */

#include "stolas_abi.h"

/* Whether STOLAS_EVENT_TEXT_CHAR reports a codepoint: printable ASCII and Latin-1. */
static inline int stolas_is_text(uint32_t codepoint) {
    return (codepoint >= 0x20u && codepoint <= 0x7Eu) || (codepoint >= 0xA0u && codepoint <= 0xFFu);
}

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

/* Latin-1 letter from U+00C0 on that has this mark (` ' ^ ~ : for diaeresis, o for ring, or a comma for cedilla), or 0. */
static inline uint32_t stolas_compose_latin1(uint32_t mark, uint32_t letter) {
    static const char letters[] = "AAAAAA CEEEEIIII NOOOOO  UUUUY  aaaaaa ceeeeiiii nooooo  uuuuy y";
    static const char marks[]   = "`'^~:o ,`'^:`'^: ~`'^~:  `'^:'  `'^~:o ,`'^:`'^: ~`'^~:  `'^:' :";
    for (uint32_t i = 0u; i < 64u; ++i) {
        if ((uint32_t)letters[i] == letter && (uint32_t)marks[i] == mark) return 0xC0u + i;
    }
    return 0u;
}

/* Text of a key press from its X11 or XKB keysym, which is the codepoint in ASCII and Latin-1. *dead is the dead key that waits
 * for a letter, or 0. Fills up to two codepoints and returns how many: an accent that the next character does not take comes
 * out in front of it, as on macOS. Control and Alt only start shortcuts. */
static inline uint32_t stolas_keysym_to_text(uint32_t keysym, uint32_t mods, uint32_t* dead, uint32_t out[2]) {
    /* From dead_grave (0xFE50) to dead_cedilla, with 0 for those that no letter of Latin-1 takes */
    static const uint8_t marks[12]   = { '`', '\'', '^', '~', 0, 0, 0, ':', 'o', 0, 0, ',' };
    static const uint8_t accents[12] = { '`', 0xB4, '^', '~', 0, 0, 0, 0xA8, 0xB0, 0, 0, 0xB8 };
    const uint32_t waiting = *dead;
    const uint32_t accent  = waiting ? accents[waiting - 0xFE50u] : 0u;
    if ((keysym >= 0xFFE1u && keysym <= 0xFFEEu) /* Shift_L..Hyper_R */ ||
        (keysym >= 0xFE01u && keysym <= 0xFE13u) /* ISO_Lock..ISO_Level5_Lock, AltGr too */ ||
        keysym == 0xFF7Eu /* Mode_switch */ || keysym == 0xFF7Fu /* Num_Lock */) {
        return 0u; /* The accent still waits: Shift comes before a capital */
    }
    *dead = 0u;
    if (mods & (STOLAS_MOD_CTRL | STOLAS_MOD_ALT)) return 0u;
    if (keysym >= 0xFE50u && keysym <= 0xFE5Bu && marks[keysym - 0xFE50u]) {
        if (keysym != waiting) *dead = keysym; /* Twice the same is the accent alone */
        out[0] = accent;
        return waiting ? 1u : 0u;
    }
    const uint32_t ch = (keysym >= 0xFFAAu && keysym <= 0xFFB9u) ? (keysym & 0x7Fu) /* Keypad */ : keysym;
    if (!stolas_is_text(ch)) return 0u;
    const uint32_t letter = waiting ? stolas_compose_latin1(marks[waiting - 0xFE50u], ch) : ch;
    out[0] = letter ? letter : accent;
    out[1] = ch;
    return (letter || ch == ' ') ? 1u : 2u;
}

#endif /* STOLAS_KEYS_H */
