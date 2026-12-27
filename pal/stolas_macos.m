#if defined(__APPLE__)

#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>
#import <QuartzCore/CAMetalLayer.h>
#include "stolas_macos.h"
#include "stolas_pointer.h"
#include <string.h>

@interface StolasWindowDelegate : NSObject <NSWindowDelegate>
@property (nonatomic, assign) StolasMacosWindow* owner;
@end

/* AppKit counts hide and unhide, so only a capture may be undone. */
static void stolas_macos_release_pointer(StolasMacosWindow* win) {
    if (!win->pointer_captured) return;
    win->pointer_captured = 0u;
    CGAssociateMouseAndMouseCursorPosition(1);
    [NSCursor unhide];
}

@implementation StolasWindowDelegate
- (BOOL)windowShouldClose:(NSWindow*)sender {
    (void)sender;
    if (self.owner) self.owner->closed = 1u;
    return NO; /* The host may prompt to save before it calls stolas_macos_close */
}
- (void)windowWillClose:(NSNotification*)notification {
    (void)notification;
    if (self.owner) self.owner->closed = 1u;
}
- (void)windowDidResignKey:(NSNotification*)notification {
    (void)notification;
    if (!self.owner) return;
    stolas_macos_release_pointer(self.owner);
    self.owner->focus_lost = 1u;
}
- (void)windowWillEnterFullScreen:(NSNotification*)notification {
    (void)notification;
    if (self.owner) self.owner->fullscreen_busy = 1u;
}
- (void)windowWillExitFullScreen:(NSNotification*)notification {
    (void)notification;
    if (self.owner) self.owner->fullscreen_busy = 1u;
}
- (void)windowDidEnterFullScreen:(NSNotification*)notification {
    (void)notification;
    [self endFullscreenTransition];
}
- (void)windowDidExitFullScreen:(NSNotification*)notification {
    (void)notification;
    [self endFullscreenTransition];
}
- (void)windowDidFailToEnterFullScreen:(NSWindow*)window {
    (void)window;
    [self endFullscreenTransition];
}
- (void)windowDidFailToExitFullScreen:(NSWindow*)window {
    (void)window;
    [self endFullscreenTransition];
}
- (void)endFullscreenTransition {
    if (!self.owner || !self.owner->ns_window) return;
    NSWindow* w = (__bridge NSWindow*)self.owner->ns_window;
    self.owner->fullscreen_busy = 0u;
    self.owner->fullscreen      = (w.styleMask & NSWindowStyleMaskFullScreen) != 0 ? 1u : 0u;
}
- (void)windowDidResize:(NSNotification*)notification {
    (void)notification;
    if (!self.owner || !self.owner->ns_window) return;
    NSWindow* w = (__bridge NSWindow*)self.owner->ns_window;
    NSRect backing = [w.contentView convertRectToBacking:w.contentView.bounds];
    const float scale = (float)w.backingScaleFactor;
    self.owner->dpi_scale = scale > 0.5f ? scale : 1.0f;
    self.owner->width     = backing.size.width > 1.0 ? (uint32_t)backing.size.width : 1u;
    self.owner->height    = backing.size.height > 1.0 ? (uint32_t)backing.size.height : 1u;
    if (self.owner->metal_layer) {
        CAMetalLayer* layer = (__bridge CAMetalLayer*)self.owner->metal_layer;
        layer.contentsScale = w.backingScaleFactor;
        layer.drawableSize  = CGSizeMake((CGFloat)self.owner->width, (CGFloat)self.owner->height);
    }
    self.owner->resized = 1u;
}
- (void)windowDidChangeBackingProperties:(NSNotification*)notification {
    [self windowDidResize:notification];
}
@end

static uint32_t stolas_macos_mod_bits(NSEventModifierFlags flags) {
    uint32_t m = 0u;
    if (flags & NSEventModifierFlagShift)   m |= STOLAS_MOD_SHIFT;
    if (flags & NSEventModifierFlagControl) m |= STOLAS_MOD_CTRL;
    if (flags & NSEventModifierFlagCommand) m |= STOLAS_MOD_CTRL;
    if (flags & NSEventModifierFlagOption)  m |= STOLAS_MOD_ALT;
    return m;
}

static uint32_t stolas_macos_keycode(unsigned short kc, NSString* chars) {
    switch (kc) {
        case 53:  return STOLAS_KEY_ESC;
        case 36:
        case 76:  return STOLAS_KEY_ENTER;
        case 51:  return STOLAS_KEY_BACKSPACE;
        case 117: return STOLAS_KEY_DELETE;
        case 48:  return STOLAS_KEY_TAB;
        case 49:  return STOLAS_KEY_SPACE;
        case 123: return STOLAS_KEY_LEFT;
        case 124: return STOLAS_KEY_RIGHT;
        case 126: return STOLAS_KEY_UP;
        case 125: return STOLAS_KEY_DOWN;
        case 115: return STOLAS_KEY_HOME;
        case 119: return STOLAS_KEY_END;
        case 122: return STOLAS_KEY_F1;
        case 96:  return STOLAS_KEY_F5;
        case 103: return STOLAS_KEY_F11;
        case 111: return STOLAS_KEY_F12;
        default: break;
    }
    if (chars && chars.length > 0) {
        unichar ch = [chars characterAtIndex:0];
        if (ch >= 'a' && ch <= 'z') return (uint32_t)(ch - 'a' + 'A');
        if (ch >= 'A' && ch <= 'Z') return (uint32_t)ch;
        if (ch >= '0' && ch <= '9') return (uint32_t)ch;
        if (ch == '`') return (uint32_t)'`';
    }
    return STOLAS_KEY_NONE;
}

static void stolas_macos_update_mouse(StolasMacosWindow* win, NSWindow* w, NSEvent* ev) {
    NSPoint pt = [ev locationInWindow];
    NSRect bounds = w.contentView.bounds;
    const float sc = win->dpi_scale > 0.5f ? win->dpi_scale : 1.0f;
    win->mouse_x = (float)pt.x * sc;
    win->mouse_y = (float)(bounds.size.height - pt.y) * sc;
}

int32_t stolas_macos_open(StolasMacosWindow* out_win, uint32_t width, uint32_t height, const char* title) {
    if (!out_win) return STOLAS_ERR_INVALID;
    memset(out_win, 0, sizeof(*out_win));
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

        const CGFloat w_pt = (CGFloat)(width > 0u ? width : 1440u);
        const CGFloat h_pt = (CGFloat)(height > 0u ? height : 900u);
        NSRect frame = NSMakeRect(0.0, 0.0, w_pt, h_pt);
        NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                  NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
        NSWindow* window = [[NSWindow alloc] initWithContentRect:frame
                                                       styleMask:style
                                                         backing:NSBackingStoreBuffered
                                                           defer:NO];
        if (!window) return STOLAS_ERR_ALLOC;

        window.releasedWhenClosed = NO; /* The default adds a release on close that ARC does not count */
        window.title = title ? [NSString stringWithUTF8String:title] : @"Stolas Window";
        window.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary; /* toggleFullScreen: needs it */
        window.acceptsMouseMovedEvents = YES;
        [window center];

        CAMetalLayer* layer = [CAMetalLayer layer];
        layer.contentsScale = window.backingScaleFactor;
        NSView* view = window.contentView;
        view.wantsLayer = YES;
        view.layer = layer;

        StolasWindowDelegate* del = [[StolasWindowDelegate alloc] init];
        del.owner = out_win;
        window.delegate = del;

        NSRect backing = [view convertRectToBacking:view.bounds];
        out_win->dpi_scale   = (float)window.backingScaleFactor;
        out_win->width       = backing.size.width > 1.0 ? (uint32_t)backing.size.width : (uint32_t)w_pt;
        out_win->height      = backing.size.height > 1.0 ? (uint32_t)backing.size.height : (uint32_t)h_pt;
        layer.drawableSize   = CGSizeMake((CGFloat)out_win->width, (CGFloat)out_win->height);

        out_win->ns_window   = (__bridge_retained void*)window;
        out_win->ns_delegate = (__bridge_retained void*)del;
        out_win->metal_layer = (__bridge_retained void*)layer;

        [window makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        [NSApp finishLaunching];
    }
    return STOLAS_OK;
}

uint32_t stolas_macos_drain_events(
    StolasMacosWindow* win,
    StolasInputEvent*  out_events,
    uint32_t           max_events,
    uint32_t*          out_resized,
    uint32_t*          out_closed,
    int32_t            wait_idle
) {
    uint32_t count = 0u;
    if (!win || !win->ns_window) return 0u;
    @autoreleasepool {
        NSWindow* w = (__bridge NSWindow*)win->ns_window;
        NSDate* first_until = wait_idle ? [NSDate distantFuture] : [NSDate distantPast];
        for (;;) {
            NSEvent* ev = [NSApp nextEventMatchingMask:NSEventMaskAny
                                             untilDate:first_until
                                                inMode:NSDefaultRunLoopMode
                                               dequeue:YES];
            first_until = [NSDate distantPast];
            if (!ev) break;

            win->key_modifiers = stolas_macos_mod_bits(ev.modifierFlags);
            const NSEventType et = ev.type;
            if (et == NSEventTypeMouseMoved || et == NSEventTypeLeftMouseDragged ||
                et == NSEventTypeRightMouseDragged || et == NSEventTypeOtherMouseDragged) {
                if (win->pointer_captured) {
                    const float sc = win->dpi_scale > 0.5f ? win->dpi_scale : 1.0f;
                    if (win->skip_delta) win->skip_delta = 0u;
                    else count = stolas_push_delta(out_events, count, out_events ? max_events : 0u, (float)ev.deltaX * sc, (float)ev.deltaY * sc);
                } else {
                    stolas_macos_update_mouse(win, w, ev);
                    if (out_events && count < max_events) {
                        out_events[count++] = (StolasInputEvent){ STOLAS_EVENT_POINTER_MOV, 0u, win->mouse_x, win->mouse_y };
                    }
                }
            } else if (et == NSEventTypeLeftMouseDown || et == NSEventTypeLeftMouseUp ||
                       et == NSEventTypeRightMouseDown || et == NSEventTypeRightMouseUp ||
                       et == NSEventTypeOtherMouseDown || et == NSEventTypeOtherMouseUp) {
                stolas_macos_update_mouse(win, w, ev);
                uint32_t btn = (et == NSEventTypeLeftMouseDown || et == NSEventTypeLeftMouseUp) ? STOLAS_MOUSE_LEFT :
                               ((et == NSEventTypeRightMouseDown || et == NSEventTypeRightMouseUp) ? STOLAS_MOUSE_RIGHT : STOLAS_MOUSE_MIDDLE);
                const int is_up = (et == NSEventTypeLeftMouseUp || et == NSEventTypeRightMouseUp || et == NSEventTypeOtherMouseUp);
                /* Skip title bar presses: AppKit can consume their release, which leaves the button held */
                if (out_events && count < max_events && (is_up || win->mouse_y >= 0.0f)) {
                    out_events[count++] = (StolasInputEvent){
                        STOLAS_EVENT_POINTER_BTN, is_up ? (btn | STOLAS_MOUSE_RELEASE_BIT) : btn, win->mouse_x, win->mouse_y
                    };
                }
            } else if (et == NSEventTypeScrollWheel) {
                if (out_events && count < max_events) {
                    out_events[count++] = (StolasInputEvent){
                        STOLAS_EVENT_POINTER_SCROLL, 0u, (float)ev.scrollingDeltaX * 0.25f, (float)ev.scrollingDeltaY * 0.25f
                    };
                }
            } else if (et == NSEventTypeKeyDown || et == NSEventTypeKeyUp) {
                const uint32_t sk = stolas_macos_keycode(ev.keyCode, ev.charactersIgnoringModifiers);
                if (sk != STOLAS_KEY_NONE && out_events && count < max_events) {
                    out_events[count++] = (StolasInputEvent){
                        et == NSEventTypeKeyDown ? STOLAS_EVENT_KEY : STOLAS_EVENT_KEY_UP,
                        sk, win->mouse_x, win->mouse_y
                    };
                }
                if (et == NSEventTypeKeyDown) {
                    NSString* s = ev.characters; /* Two characters when a dead key does not combine with this one */
                    for (NSUInteger i = 0u; i < s.length && out_events && count < max_events; ++i) {
                        const uint32_t ch = stolas_macos_text_char([s characterAtIndex:i], win->key_modifiers);
                        if (ch != 0u) {
                            out_events[count++] = (StolasInputEvent){
                                STOLAS_EVENT_TEXT_CHAR, ch, win->mouse_x, win->mouse_y
                            };
                        }
                    }
                }
            }
            [NSApp sendEvent:ev];
        }
        [NSApp updateWindows];
    }
    if (win->focus_lost && out_events && count < max_events) {
        win->focus_lost = 0u;
        win->key_modifiers = 0u;
        out_events[count++] = (StolasInputEvent){ STOLAS_EVENT_FOCUS_LOST, 0u, win->mouse_x, win->mouse_y };
    }
    if (out_resized) { *out_resized = win->resized; win->resized = 0u; }
    if (out_closed)  { *out_closed  = win->closed;  win->closed  = 0u; }
    return count;
}

void stolas_macos_set_cursor(StolasMacosWindow* win, uint32_t cursor_shape) {
    if (!win || win->cursor_shape == cursor_shape) return;
    win->cursor_shape = cursor_shape;
    @autoreleasepool {
        NSCursor* cur = [NSCursor arrowCursor];
        switch (cursor_shape) {
            case STOLAS_CURSOR_POINTER:   cur = [NSCursor pointingHandCursor]; break;
            case STOLAS_CURSOR_TEXT:      cur = [NSCursor IBeamCursor];        break;
            case STOLAS_CURSOR_RESIZE_EW: cur = [NSCursor resizeLeftRightCursor]; break;
            case STOLAS_CURSOR_RESIZE_NS: cur = [NSCursor resizeUpDownCursor]; break;
            case STOLAS_CURSOR_GRAB:      cur = [NSCursor openHandCursor];     break;
            case STOLAS_CURSOR_GRABBING:  cur = [NSCursor closedHandCursor];   break;
            case STOLAS_CURSOR_CROSSHAIR: cur = [NSCursor crosshairCursor];    break;
            default: break;
        }
        [cur set];
    }
}

int32_t stolas_macos_set_pointer_capture(StolasMacosWindow* win, int32_t captured) {
    if (!win || !win->ns_window) return STOLAS_ERR_INVALID;
    if ((captured != 0) == (win->pointer_captured != 0u)) return STOLAS_OK;
    @autoreleasepool {
        if (!captured) {
            stolas_macos_release_pointer(win);
            return STOLAS_OK;
        }
        NSWindow* w = (__bridge NSWindow*)win->ns_window;
        if (!w.keyWindow) return STOLAS_ERR_IO;
        const NSRect view = w.contentView.frame;
        win->skip_delta = 0u;
        if (!NSPointInRect(w.mouseLocationOutsideOfEventStream, view)) {
            /* The pointer stands still from here on, and clicks go to whatever it is over */
            const float sc = win->dpi_scale > 0.5f ? win->dpi_scale : 1.0f;
            const NSRect on_screen = [w convertRectToScreen:view];
            CGWarpMouseCursorPosition(CGPointMake(
                NSMidX(on_screen), CGDisplayBounds(CGMainDisplayID()).size.height - NSMidY(on_screen)
            ));
            win->mouse_x    = (float)view.size.width * 0.5f * sc;
            win->mouse_y    = (float)view.size.height * 0.5f * sc;
            win->skip_delta = 1u; /* The next event counts the warp as motion */
        }
        CGAssociateMouseAndMouseCursorPosition(0);
        [NSCursor hide];
        win->pointer_captured = 1u;
    }
    return STOLAS_OK;
}

void stolas_macos_set_fullscreen(StolasMacosWindow* win, int32_t fullscreen) {
    if (!win || !win->ns_window || win->fullscreen_busy) return;
    @autoreleasepool {
        NSWindow* w = (__bridge NSWindow*)win->ns_window;
        const int now = (w.styleMask & NSWindowStyleMaskFullScreen) != 0;
        if (now != (fullscreen != 0)) [w toggleFullScreen:nil];
    }
}

void stolas_macos_close(StolasMacosWindow* win) {
    if (!win) return;
    @autoreleasepool {
        stolas_macos_release_pointer(win);
        if (win->ns_window) {
            NSWindow* w = (__bridge_transfer NSWindow*)win->ns_window;
            w.delegate = nil;
            [w close];
            win->ns_window = NULL;
        }
        if (win->ns_delegate) {
            (void)(__bridge_transfer StolasWindowDelegate*)win->ns_delegate;
            win->ns_delegate = NULL;
        }
        if (win->metal_layer) {
            (void)(__bridge_transfer CAMetalLayer*)win->metal_layer;
            win->metal_layer = NULL;
        }
    }
}

#else

typedef int stolas_macos_nonempty_tu;

#endif /* __APPLE__ */
