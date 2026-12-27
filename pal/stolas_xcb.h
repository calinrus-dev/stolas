#ifndef STOLAS_XCB_H
#define STOLAS_XCB_H

/*
 * Minimal dynamic XCB ABI definitions (zero compile-time X11/XCB header dependency).
 * Strictly <stdint.h> types only.
 */
#include "stolas_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct xcb_connection_t xcb_connection_t;

typedef struct xcb_screen_t {
    uint32_t root;
    uint32_t default_colormap;
    uint32_t white_pixel;
    uint32_t black_pixel;
    uint32_t current_input_masks;
    uint16_t width_in_pixels;
    uint16_t height_in_pixels;
    uint16_t width_in_millimeters;
    uint16_t height_in_millimeters;
    uint16_t min_installed_maps;
    uint16_t max_installed_maps;
    uint32_t root_visual;
    uint8_t  backing_stores;
    uint8_t  save_unders;
    uint8_t  root_depth;
    uint8_t  allowed_depths_len;
} xcb_screen_t;
STOLAS_STATIC_ASSERT(sizeof(xcb_screen_t) == 40, "xcb_screen_t must be 40 bytes");

typedef struct xcb_screen_iterator_t {
    xcb_screen_t* data;
    int32_t       rem;
    int32_t       index;
} xcb_screen_iterator_t;

typedef struct xcb_void_cookie_t       { uint32_t sequence; } xcb_void_cookie_t;
typedef struct xcb_intern_atom_cookie_t { uint32_t sequence; } xcb_intern_atom_cookie_t;

typedef struct xcb_intern_atom_reply_t {
    uint8_t  response_type;
    uint8_t  pad0;
    uint16_t sequence;
    uint32_t length;
    uint32_t atom;
} xcb_intern_atom_reply_t;

typedef struct xcb_generic_event_t {
    uint8_t  response_type;
    uint8_t  pad0;
    uint16_t sequence;
    uint32_t pad[7];
    uint32_t full_sequence;
} xcb_generic_event_t;

typedef struct xcb_configure_notify_event_t {
    uint8_t  response_type;
    uint8_t  pad0;
    uint16_t sequence;
    uint32_t event;
    uint32_t window;
    uint32_t above_sibling;
    int16_t  x;
    int16_t  y;
    uint16_t width;
    uint16_t height;
    uint16_t border_width;
    uint8_t  override_redirect;
    uint8_t  pad1;
} xcb_configure_notify_event_t;

typedef struct xcb_pointer_event_t {
    uint8_t  response_type;
    uint8_t  detail;
    uint16_t sequence;
    uint32_t time;
    uint32_t root;
    uint32_t event;
    uint32_t child;
    int16_t  root_x;
    int16_t  root_y;
    int16_t  event_x;
    int16_t  event_y;
    uint16_t state;
    uint8_t  same_screen;
    uint8_t  pad0;
} xcb_pointer_event_t;

typedef struct xcb_client_message_event_t {
    uint8_t  response_type;
    uint8_t  format;
    uint16_t sequence;
    uint32_t window;
    uint32_t type;
    uint32_t data32[5];
} xcb_client_message_event_t;

typedef struct xcb_extension_t        xcb_extension_t;
typedef struct xcb_protocol_request_t xcb_protocol_request_t;
struct iovec;

typedef void                 (*PFN_xcb_disconnect)(xcb_connection_t*);
typedef int32_t              (*PFN_xcb_flush)(xcb_connection_t*);
typedef xcb_generic_event_t* (*PFN_xcb_poll_for_event)(xcb_connection_t*);
typedef void*                (*PFN_xcb_wait_for_reply)(xcb_connection_t*, uint32_t, void**);
typedef xcb_void_cookie_t    (*PFN_xcb_send_event)(xcb_connection_t*, uint8_t, uint32_t, uint32_t, const char*);
typedef xcb_void_cookie_t    (*PFN_xcb_get_property)(xcb_connection_t*, uint8_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
typedef xcb_void_cookie_t    (*PFN_xcb_grab_pointer)(xcb_connection_t*, uint8_t, uint32_t, uint16_t, uint8_t, uint8_t, uint32_t, uint32_t, uint32_t);
typedef xcb_void_cookie_t    (*PFN_xcb_ungrab_pointer)(xcb_connection_t*, uint32_t);
typedef xcb_void_cookie_t    (*PFN_xcb_query_pointer)(xcb_connection_t*, uint32_t);
typedef xcb_void_cookie_t    (*PFN_xcb_warp_pointer)(xcb_connection_t*, uint32_t, uint32_t, int16_t, int16_t, uint16_t, uint16_t, int16_t, int16_t);
typedef uint32_t             (*PFN_xcb_send_request)(xcb_connection_t*, int32_t, struct iovec*, const xcb_protocol_request_t*);

/* Pointer capture state, private to stolas_xcb.c. Pairs hold x and y. */
typedef struct StolasXcbCapture {
    PFN_xcb_grab_pointer   grab_pointer;
    PFN_xcb_ungrab_pointer ungrab_pointer;
    PFN_xcb_query_pointer  query_pointer;
    PFN_xcb_warp_pointer   warp_pointer;
    PFN_xcb_send_request   send_request;
    uint32_t               xi_opcode;    /* XInput with raw motion, or 0 */
    uint32_t               switch_seq;   /* Request of the last capture or release */
    uint32_t               switching;    /* Events from before that request can still come */
    uint32_t               warp_seq;     /* Request of the last warp to the middle */
    uint32_t               warping;      /* Its motion event is still to come */
    int32_t                warp_to[2];   /* In the window */
    int32_t                last[2];      /* Last pointer position, on the screen */
    int32_t                origin[2];    /* Of the window, on the screen */
    int32_t                screen[2];    /* Size */
    float                  raw[2];       /* Raw motion since the last pointer position */
    uint32_t               raw_holds;    /* What the events so far showed that to be */
} StolasXcbCapture;

/* Keyboard layout, private to stolas_xcb.c */
typedef struct StolasXcbKeyboard {
    uint32_t xkb_event; /* Type of the events of XKEYBOARD, or 0 without it: then keys type their US legends */
    uint32_t stale;     /* The map changed, or was never read */
    uint32_t dead_key;  /* Keysym that waits for a letter, or 0 */
    uint8_t* map;       /* Reply to XkbGetMap */
} StolasXcbKeyboard;

typedef struct StolasXcbWindow {
    void*                  lib;
    xcb_connection_t*      conn;
    uint32_t               win;
    uint32_t               atom_wm_delete;
    int32_t                fd;
    uint32_t               width;
    uint32_t               height;
    float                  mouse_x;
    float                  mouse_y;
    uint32_t               key_modifiers;
    PFN_xcb_disconnect     disconnect;
    PFN_xcb_flush          flush;
    PFN_xcb_poll_for_event poll_for_event;
    void*                  fn_change_attrs;
    void*                  fn_free_cursor;
    uint32_t               cursors[9]; /* STOLAS_CURSOR_* and the hidden one */
    uint32_t               cur_cursor_shape;
    uint32_t               pointer_captured;
    uint32_t               fullscreen; /* Last request, or what the window manager did since */
    uint32_t               focus_lost;
    uint32_t               root;
    uint32_t               atom_wm_state;
    uint32_t               atom_fullscreen;
    PFN_xcb_wait_for_reply wait_for_reply;
    PFN_xcb_send_event     send_event;
    PFN_xcb_get_property   get_property;
    StolasXcbCapture       capture;
    StolasXcbKeyboard      keyboard;
} StolasXcbWindow;

int32_t  stolas_xcb_window_create(StolasXcbWindow* w, uint32_t width, uint32_t height, const char* title);
uint32_t stolas_xcb_drain_events(
    StolasXcbWindow*  w,
    StolasInputEvent* out_events,
    uint32_t           max_events,
    uint32_t*          out_resized,
    uint32_t*          out_closed
);
void     stolas_xcb_set_cursor(StolasXcbWindow* w, uint32_t cursor_shape);
/* Hides the pointer, keeps it in the window and turns its motion into STOLAS_EVENT_POINTER_DELTA. mouse_x and mouse_y hold
 * still until the release, which puts the pointer back there. Losing the focus releases it too, and until the focus comes
 * back this fails with STOLAS_ERR_IO, as it does before the window is on screen or while another client holds the pointer.
 * Hosts can call it every frame. */
int32_t  stolas_xcb_set_pointer_capture(StolasXcbWindow* w, int32_t captured);
/* Asks the window manager. The new size arrives as STOLAS_EVENT_RESIZE. */
void     stolas_xcb_set_fullscreen(StolasXcbWindow* w, int32_t fullscreen);
void     stolas_xcb_window_destroy(StolasXcbWindow* w);

#ifdef __cplusplus
}
#endif

#endif /* STOLAS_XCB_H */
