from std.utils import StaticTuple
from ui.primitive import UIPrimitive
from ui.input import (
    UI_BTN_LEFT,
    UI_CURSOR_POINTER,
    UI_CURSOR_RESIZE_EW,
    UI_MOD_SHIFT,
    ui_format_f32_into,
)
from ui.layout import (
    UiContext,
    UiRect,
    ui_emit_bytes_ctx,
    ui_hit_test,
    ui_measure_bytes_ctx,
    ui_push_prim,
)
from ui.widgets import UiScrubResult, ui_label, ui_panel


@always_inline
def ui_ease_towards(
    mut current: Float32, target: Float32, dt_seconds: Float32, speed: Float32 = 14.0,
) -> Bool:
    """Critically damped frame-rate-independent ease that snaps cleanly to `target` for 0.0% idle settle."""
    var diff = target - current
    if abs(diff) <= 0.002:
        current = target
        return False
    var step = min(max(dt_seconds * speed, Float32(0.0)), Float32(1.0))
    current += diff * step
    if abs(target - current) <= 0.002:
        current = target
        return False
    return True


def ui_progress_bar(
    mut ctx: UiContext, rect: UiRect, fraction: Float32,
    fill_rgba8: UInt32 = 0, label: String = String(""),
):
    """Bounded [0, 1] rounded progress bar with optional centered text label."""
    if not ctx.clip.rect_visible(rect):
        return
    var f = min(max(fraction, Float32(0.0)), Float32(1.0))
    var cl = ctx.clip.current().intersect(rect)
    ui_panel(ctx, rect, ctx.theme.bg_input, ctx.theme.border_subtle, ctx.theme.radius_sm, ctx.theme.border_px)
    var fw = max(rect.w - 2.0, Float32(0.0)) * f
    if fw > 1.0:
        var fc = ctx.theme.accent if fill_rgba8 == 0 else fill_rgba8
        ui_push_prim(ctx, UIPrimitive.panel_clipped(
            rect.x + 1.0, rect.y + 1.0, rect.x + 1.0 + fw, rect.y1() - 1.0,
            cl.x, cl.y, cl.x1(), cl.y1(), fc, 0, ctx.theme.radius_sm, 0,
        ))
    if len(label.as_bytes()) > 0:
        ui_label(ctx, rect, label, ctx.theme.text_primary, ctx.theme.font_sm, False, True)


def ui_slider_f32(
    mut ctx: UiContext, id: UInt64, rect: UiRect, label: String,
    mut value: Float32, min_val: Float32, max_val: Float32,
    accent_rgba: UInt32 = 0, decimals: Int = 2,
) -> UiScrubResult:
    """Tactile horizontal slider with filled accent track, circular thumb, click-jump, and Shift fine drag."""
    var res = UiScrubResult.none()
    var span = max(max_val - min_val, Float32(1e-6))
    var has_lbl = len(label.as_bytes()) > 0
    var lbl_w = min(rect.w * Float32(0.32), ctx.theme.scaled(96.0)) if has_lbl else Float32(0.0)
    var val_w = ctx.theme.scaled(46.0)
    var gap = ctx.theme.pad_xs
    var track_x = rect.x + (lbl_w + gap if has_lbl else Float32(0.0))
    var track_w = max(rect.w - (lbl_w + gap if has_lbl else Float32(0.0)) - val_w - gap, ctx.theme.scaled(24.0))
    var track_r = UiRect(track_x, rect.y, track_w, rect.h)
    var hov = ui_hit_test(ctx, track_r)

    if hov:
        ctx.input.hot_id = id
        ctx.input.hover_consumed = True
        ctx.input.cursor_shape = UI_CURSOR_POINTER
        if ctx.input.mouse_pressed(UI_BTN_LEFT):
            ctx.input.active_id = id
            ctx.input.drag_origin_x = ctx.input.mouse_x
            var click_t = min(max((ctx.input.mouse_x - track_x) / max(track_w, Float32(1.0)), Float32(0.0)), Float32(1.0))
            var next_v = min_val + click_t * span
            if abs(next_v - value) > 1e-6:
                value = next_v
                res.changed = True
            ctx.input.drag_start_val = value
            ctx.input.drag_moved = True

    if ctx.input.active_id == id:
        if ctx.input.mouse_down(UI_BTN_LEFT):
            var next_v: Float32
            if (ctx.input.modifiers & UI_MOD_SHIFT) != 0:
                var dx = ctx.input.mouse_x - ctx.input.drag_origin_x
                next_v = min(max(ctx.input.drag_start_val + (dx / max(track_w, Float32(1.0))) * span * 0.1, min_val), max_val)
            else:
                var drag_t = min(max((ctx.input.mouse_x - track_x) / max(track_w, Float32(1.0)), Float32(0.0)), Float32(1.0))
                next_v = min_val + drag_t * span
            if abs(next_v - value) > 1e-6:
                value = next_v
                res.changed = True
            ctx.input.cursor_shape = UI_CURSOR_RESIZE_EW
            ctx.input.hover_consumed = True
        elif ctx.input.mouse_released(UI_BTN_LEFT):
            res.committed = True
            ctx.input.active_id = 0
            ctx.input.drag_moved = False

    if not ctx.clip.rect_visible(rect):
        return res
    if has_lbl:
        ui_label(ctx, UiRect(rect.x, rect.y, lbl_w, rect.h), label, ctx.theme.text_secondary, ctx.theme.font_sm)

    var cl = ctx.clip.current().intersect(rect)
    var frac = min(max((value - min_val) / span, Float32(0.0)), Float32(1.0))
    var is_act = ctx.input.active_id == id
    var acc = ctx.theme.accent if accent_rgba == 0 else accent_rgba
    var rail_h = max(ctx.theme.scaled(4.0), Float32(3.0))
    var rail_y = rect.y + (rect.h - rail_h) * 0.5
    var rail_rad = UInt8(min(max(Int(rail_h * 0.5 + 0.5), 1), 8))
    ui_push_prim(ctx, UIPrimitive.panel_clipped(
        track_x, rail_y, track_x + track_w, rail_y + rail_h,
        cl.x, cl.y, cl.x1(), cl.y1(), ctx.theme.bg_input, ctx.theme.border_subtle, rail_rad, UInt8(1),
    ))
    var thumb_x = track_x + track_w * frac
    if thumb_x > track_x + 1.0:
        ui_push_prim(ctx, UIPrimitive.panel_clipped(
            track_x, rail_y, thumb_x, rail_y + rail_h,
            cl.x, cl.y, cl.x1(), cl.y1(), acc, 0, rail_rad, 0,
        ))
    var thumb_px = Float32(6.5) if is_act else (Float32(6.0) if hov else Float32(5.0))
    var thumb_r = ctx.theme.scaled(thumb_px)
    var cy = rect.y + rect.h * 0.5
    var knob_rad = UInt8(min(max(Int(thumb_r + 0.5), 3), 24))
    var knob_bg = ctx.theme.text_primary if (hov or is_act) else acc
    ui_push_prim(ctx, UIPrimitive.panel_clipped(
        thumb_x - thumb_r, cy - thumb_r, thumb_x + thumb_r, cy + thumb_r,
        cl.x, cl.y, cl.x1(), cl.y1(), knob_bg, acc, knob_rad, UInt8(1),
    ))

    var num_buf = StaticTuple[UInt8, 32](fill=0)
    var np = Pointer[UInt8, MutUntrackedOrigin](unsafe_from_address=Int(Pointer(to=num_buf)))
    var n_len = ui_format_f32_into(value, decimals, np, 31)
    var im_np = Pointer[UInt8, ImmutAnyOrigin](unsafe_from_address=Int(Pointer(to=num_buf)))
    var nw = ui_measure_bytes_ctx(ctx, im_np, n_len, ctx.theme.font_sm)
    var nx = max(track_x + track_w + gap, rect.x1() - nw)
    var ty = rect.y + (rect.h - ctx.theme.font_sm) * 0.5
    _ = ui_emit_bytes_ctx(ctx, nx, ty, im_np, n_len, ctx.theme.font_sm, ctx.theme.text_primary, cl)
    _ = num_buf[0]
    return res
