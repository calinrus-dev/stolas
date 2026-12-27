#ifndef STOLAS_ABI_H
#define STOLAS_ABI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_MSC_VER) && !defined(__clang__)
  #define STOLAS_ALIGN(N) __declspec(align(N))
  #define STOLAS_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
  #define STOLAS_EXPORT __declspec(dllexport)
#else
  #define STOLAS_ALIGN(N) __attribute__((aligned(N)))
  #define STOLAS_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
  #define STOLAS_EXPORT __attribute__((visibility("default")))
#endif

#define STOLAS_ABI_VERSION 1u

/* Status codes */
#define STOLAS_OK          0
#define STOLAS_ERR_INVALID -1
#define STOLAS_ERR_ALLOC   -2
#define STOLAS_ERR_IO      -3
#define STOLAS_ERR_THREAD  -4
#define STOLAS_ERR_LIMIT   -5

/* Platform IDs */
#define STOLAS_PLATFORM_WIN64   1u
#define STOLAS_PLATFORM_LINUX   2u
#define STOLAS_PLATFORM_MACOS   3u
#define STOLAS_PLATFORM_ANDROID 4u

/* Input event kinds (StolasInputEvent.kind) */
#define STOLAS_EVENT_NONE           0u
#define STOLAS_EVENT_POINTER_MOV    1u
#define STOLAS_EVENT_POINTER_BTN    2u
#define STOLAS_EVENT_KEY            3u
#define STOLAS_EVENT_RESIZE         4u
#define STOLAS_EVENT_TEXT_CHAR      5u /* code=Unicode codepoint, printable ASCII or Latin-1 */
#define STOLAS_EVENT_POINTER_SCROLL 6u
#define STOLAS_EVENT_KEY_UP         7u
#define STOLAS_EVENT_FOCUS_LOST     8u /* Release held keys and buttons: their own events went elsewhere. Ends pointer capture */
#define STOLAS_EVENT_GAMEPAD_BTN    9u /* code=STOLAS_PAD_BTN_*, x=1.0 pressed / 0.0 released, y=pad_index */
#define STOLAS_EVENT_GAMEPAD_AXIS   10u /* code=STOLAS_PAD_AXIS_*, x=normalized value, y=pad_index */
#define STOLAS_EVENT_GAMEPAD_CONN   11u /* code=pad_index, x=1.0 connected / 0.0 disconnected */
#define STOLAS_EVENT_POINTER_DELTA  12u /* Replaces POINTER_MOV during pointer capture: x=dx, y=dy in the same pixels */

/* Standard gamepad button and axis codes */
/* Face buttons go by position, as in XInput: A bottom, B right, X left, Y top */
#define STOLAS_PAD_MAX_COUNT  4u
#define STOLAS_PAD_BTN_A      0u
#define STOLAS_PAD_BTN_B      1u
#define STOLAS_PAD_BTN_X      2u
#define STOLAS_PAD_BTN_Y      3u
#define STOLAS_PAD_BTN_LB     4u
#define STOLAS_PAD_BTN_RB     5u
#define STOLAS_PAD_BTN_BACK   6u
#define STOLAS_PAD_BTN_START  7u
#define STOLAS_PAD_BTN_GUIDE  8u
#define STOLAS_PAD_BTN_LS     9u
#define STOLAS_PAD_BTN_RS     10u
#define STOLAS_PAD_BTN_UP     11u
#define STOLAS_PAD_BTN_DOWN   12u
#define STOLAS_PAD_BTN_LEFT   13u
#define STOLAS_PAD_BTN_RIGHT  14u
#define STOLAS_PAD_BTN_COUNT  15u

#define STOLAS_PAD_AXIS_LX    0u
#define STOLAS_PAD_AXIS_LY    1u
#define STOLAS_PAD_AXIS_RX    2u
#define STOLAS_PAD_AXIS_RY    3u
#define STOLAS_PAD_AXIS_LT    4u
#define STOLAS_PAD_AXIS_RT    5u
#define STOLAS_PAD_AXIS_COUNT 6u

/* Normalized cross-platform key codes (letters use ASCII 'A'..'Z', digits '0'..'9') */
#define STOLAS_KEY_NONE      0u
#define STOLAS_KEY_ESC       1u
#define STOLAS_KEY_ENTER     2u
#define STOLAS_KEY_BACKSPACE 3u
#define STOLAS_KEY_DELETE    4u
#define STOLAS_KEY_TAB       5u
#define STOLAS_KEY_SPACE     6u
#define STOLAS_KEY_LEFT      7u
#define STOLAS_KEY_RIGHT     8u
#define STOLAS_KEY_UP        9u
#define STOLAS_KEY_DOWN      10u
#define STOLAS_KEY_HOME      11u
#define STOLAS_KEY_END       12u
#define STOLAS_KEY_F1        13u
#define STOLAS_KEY_F11       14u
#define STOLAS_KEY_F12       15u
#define STOLAS_KEY_F5        16u

/* Modifier bitmask */
#define STOLAS_MOD_SHIFT 1u
#define STOLAS_MOD_CTRL  2u
#define STOLAS_MOD_ALT   4u

/* Pointer button codes */
#define STOLAS_MOUSE_LEFT        1u
#define STOLAS_MOUSE_MIDDLE      2u
#define STOLAS_MOUSE_RIGHT       3u
#define STOLAS_MOUSE_RELEASE_BIT 0x100u

/* Cursor shape hints */
#define STOLAS_CURSOR_DEFAULT   0u
#define STOLAS_CURSOR_POINTER   1u
#define STOLAS_CURSOR_TEXT      2u
#define STOLAS_CURSOR_RESIZE_EW 3u
#define STOLAS_CURSOR_RESIZE_NS 4u
#define STOLAS_CURSOR_GRAB      5u
#define STOLAS_CURSOR_GRABBING  6u
#define STOLAS_CURSOR_CROSSHAIR 7u

/* Job pool & thread callback contracts (<= 4 scalar/pointer arguments) */
typedef void (*StolasJobFn)(
    void*    ctx,
    uint32_t begin_index,
    uint32_t end_index,
    uint32_t worker_id
);

typedef void (*StolasWorkJobFn)(
    uint32_t start_item,
    uint32_t end_item,
    uint32_t worker_id,
    void*    ctx
);

typedef void (*StolasThreadFn)(void* ctx);

/* 16-byte normalized input event */
typedef struct StolasInputEvent {
    uint32_t kind;
    uint32_t code;
    float    x;
    float    y;
} StolasInputEvent;

STOLAS_STATIC_ASSERT(sizeof(StolasInputEvent) == 16, "StolasInputEvent must be 16 bytes");

/* 64-byte GPU instanced SDF + MTSDF UI primitive */
typedef struct STOLAS_ALIGN(64) StolasUIPrimitive {
    float    rect[4];
    float    clip_rect[4];
    uint16_t uv_fp16[4];
    uint8_t  radii_px[4];
    uint8_t  style_u8[4];
    uint32_t bg_rgba8;
    uint32_t fg_rgba8;
    uint32_t border_rgba8;
    uint32_t glyph_or_tex_id;
} StolasUIPrimitive;

STOLAS_STATIC_ASSERT(sizeof(StolasUIPrimitive) == 64, "StolasUIPrimitive must be 64 bytes");

/* 32-byte GPU UI shader push constants (matches shaders/ui_sdf.slang) */
typedef struct StolasUIPushGPU {
    uint64_t bda_ui_primitives;
    float    fb_width;
    float    fb_height;
    float    mouse_x;
    float    mouse_y;
    uint32_t flags;
    uint32_t pad;
} StolasUIPushGPU;

STOLAS_STATIC_ASSERT(sizeof(StolasUIPushGPU) == 32, "StolasUIPushGPU must be 32 bytes");

/* Official DLPack v1.0 C ABI structures (https://dmlc.github.io/dlpack/latest/) */
#define STOLAS_DLPACK_MAJOR_VERSION 1u
#define STOLAS_DLPACK_MINOR_VERSION 0u

#define STOLAS_KDL_CPU    1
#define STOLAS_KDL_CUDA   2
#define STOLAS_KDL_VULKAN 7

#define STOLAS_DLPACK_INT   0u
#define STOLAS_DLPACK_UINT  1u
#define STOLAS_DLPACK_FLOAT 2u

typedef struct StolasDLPackVersion {
    uint32_t major;
    uint32_t minor;
} StolasDLPackVersion;

typedef struct StolasDLDevice {
    int32_t device_type;
    int32_t device_id;
} StolasDLDevice;

typedef struct StolasDLDataType {
    uint8_t  code;
    uint8_t  bits;
    uint16_t lanes;
} StolasDLDataType;

typedef struct StolasDLTensor {
    void*            data;
    StolasDLDevice   device;
    int32_t          ndim;
    StolasDLDataType dtype;
    int64_t*         shape;
    int64_t*         strides;
    uint64_t         byte_offset;
} StolasDLTensor;

typedef struct StolasDLManagedTensorVersioned {
    StolasDLPackVersion version;
    void*               manager_ctx;
    void (*deleter)(struct StolasDLManagedTensorVersioned* self);
    uint64_t            flags;
    StolasDLTensor      dl_tensor;
} StolasDLManagedTensorVersioned;

#ifdef __cplusplus
}
#endif

#endif /* STOLAS_ABI_H */
