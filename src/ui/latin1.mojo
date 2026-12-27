from std.utils import StaticTuple
from ui.theme import _hex_nibble

# Latin-1 Supplement (U+00A0..U+00FF) of the embedded atlas, which keeps each glyph in the cell of its codepoint.
# A letter with a diacritic is its ASCII 5x7 glyph plus a mark. The other glyphs are strokes on the same grid at twice its
# resolution. In a path each point is two hex digits: x from 0 to 8, and y from 0 to d with the baseline at c. A space lifts
# the pen, and a point alone is a dot.
comptime LATIN1_FIRST: Int = 0xA0
comptime LATIN1_LAST: Int = 0xFF
comptime LATIN1_MAX_STROKES: Int = 24

comptime MARK_NONE: Int = 0
comptime MARK_GRAVE: Int = 1
comptime MARK_ACUTE: Int = 2
comptime MARK_CIRCUMFLEX: Int = 3
comptime MARK_TILDE: Int = 4
comptime MARK_DIAERESIS: Int = 5
comptime MARK_RING: Int = 6
comptime MARK_CEDILLA: Int = 7


struct GlyphStrokes(Copyable, Movable):
    """Round strokes of a glyph, and where the rows of the 5x7 glyph under them go. A cell is 16 units wide and high."""
    var ax: StaticTuple[Float32, LATIN1_MAX_STROKES]
    var ay: StaticTuple[Float32, LATIN1_MAX_STROKES]
    var bx: StaticTuple[Float32, LATIN1_MAX_STROKES]
    var by: StaticTuple[Float32, LATIN1_MAX_STROKES]
    var count: Int
    var pen: Float32  # Radius
    var top: Float32
    var pitch: Float32

    def __init__(out self):
        self.ax = StaticTuple[Float32, LATIN1_MAX_STROKES](fill=0.0); self.ay = StaticTuple[Float32, LATIN1_MAX_STROKES](fill=0.0)
        self.bx = StaticTuple[Float32, LATIN1_MAX_STROKES](fill=0.0); self.by = StaticTuple[Float32, LATIN1_MAX_STROKES](fill=0.0)
        self.count = 0; self.pen = 0.80; self.top = 2.6; self.pitch = 1.8

    def draw(mut self, path: StringSpan, top: Float32 = 2.6, step: Float32 = 0.9):
        """Adds a path whose row 0 is at `top`, with `step` between rows."""
        var p = path.as_bytes()
        var x0: Float32 = 0.0; var y0: Float32 = 0.0
        var pen_up = True
        var i = 0
        while i < len(p):
            if p[i] == 32:
                pen_up = True; i += 1
                continue
            var x1 = Float32(3.5) + Float32(_hex_nibble(p[i])) * Float32(1.125)
            var y1 = top + Float32(_hex_nibble(p[i + 1])) * step
            if pen_up:
                x0 = x1; y0 = y1; pen_up = False
            self.ax[self.count] = x0; self.ay[self.count] = y0
            self.bx[self.count] = x1; self.by[self.count] = y1
            self.count += 1
            x0 = x1; y0 = y1; i += 2


@always_inline
def _byte_at(table: StringLiteral, i: Int) -> Int:
    return Int(table.as_bytes()[i])


def latin1_base(code: Int) -> Int:
    """ASCII letter under the diacritic, or for any other Latin-1 glyph the ASCII one closest in width. ASCII stays as it is."""
    if code < LATIN1_FIRST or code > LATIN1_LAST:
        return code
    return _byte_at(" !c000|s`@*<+-@`*+**`u0.`**>%%%?AAAAAAWCEEEEIIIIDNOOOOO+OUUUUYPbaaaaaawceeeeiiiionooooo+ouuuuypy", code - LATIN1_FIRST)


def latin1_compose(code: Int, mut g: GlyphStrokes) -> Bool:
    """Draws a glyph. Returns whether it lacks its letter: then the 5x7 glyph of `latin1_base` goes on the rows of `g`."""
    var mark = MARK_NONE
    if code >= 0xC0:
        mark = _byte_at("1234560712351235041234500123520012345607123512350412345001235205", code - 0xC0) - 48
    if mark == MARK_NONE:
        _draw_symbol(code, g)
        return False
    var capital = code < 0xE0
    if mark == MARK_CEDILLA:
        # The letter ends higher to leave room below: rows 0..6 of a capital and 2..6 of the others end at 12
        g.top = Float32(2.6) if capital else Float32(3.3)
        g.pitch = (Float32(12.0) - g.top) / Float32(6.0)
        g.pen = 0.65
        g.draw("405234", 12.0, 0.625)
        return True
    var top = Float32(1.45) if capital else Float32(1.9)
    var step = Float32(0.30) if capital else Float32(0.425)
    g.pen = Float32(0.62) if capital else Float32(0.70)
    if capital:
        g.top = 5.0; g.pitch = 1.4
    if mark == MARK_GRAVE: g.draw("3054", top, step)
    elif mark == MARK_ACUTE: g.draw("5034", top, step)
    elif mark == MARK_CIRCUMFLEX: g.draw("244064", top, step)
    elif mark == MARK_TILDE: g.draw("13213042546371", top, step)
    elif mark == MARK_DIAERESIS:
        g.pen = 0.85
        g.draw("22 62", top, step)
    else:  # The ring needs height for its hole, so it sits on the A
        g.pen = 0.50
        g.draw("30506254342230", Float32(1.35) if capital else Float32(1.6), Float32(0.55) if capital else Float32(0.60))
    return True


def _draw_symbol(code: Int, mut g: GlyphStrokes):
    if code == 0xA9 or code == 0xAA or code == 0xAE or code == 0xB2 or code == 0xB3 or (code >= 0xB9 and code <= 0xBE and code != 0xBB):
        g.pen = 0.55  # Small figures inside of the glyph
    if code == 0xA1: g.draw("40 444c")  # Inverted !
    elif code == 0xA2: g.draw("84622204082a6a88 404c")  # Cent
    elif code == 0xA3: g.draw("826040222a0c8c 0666")  # Pound
    elif code == 0xA4: g.draw("335375775939171533 0224 8264 0a28 8a68")  # Currency
    elif code == 0xA5: g.draw("004580 454c 1777 1a7a")  # Yen
    elif code == 0xA6: g.draw("4044 484c")  # Broken bar
    elif code == 0xA7: g.draw("80200224648668280624 688a6c0c")  # Section
    elif code == 0xA8: g.draw("21 61")  # Diaeresis
    elif code == 0xA9: g.draw("226284886a2a080422 6554342527385867")  # Copyright
    elif code == 0xAA: g.draw("205061663625243363 2969")  # Feminine ordinal
    elif code == 0xAB: g.draw("34073a 84578a")  # Left guillemet
    elif code == 0xAC: g.draw("058589")  # Not
    elif code == 0xAD: g.draw("2666")  # Soft hyphen
    elif code == 0xAE: g.draw("226284886a2a080422 383454655636 4668")  # Registered
    elif code == 0xAF: g.draw("1070")  # Macron
    elif code == 0xB0: g.draw("305061635434232130")  # Degree
    elif code == 0xB1: g.draw("0484 4048 0c8c")  # Plus-minus
    elif code == 0xB2: g.draw("21305061622666")  # Superscript 2
    elif code == 0xB3: g.draw("205061625333 5364655626")  # Superscript 3
    elif code == 0xB4: g.draw("6024")  # Acute
    elif code == 0xB5: g.draw("040d 092b6b89 848b")  # Micro
    elif code == 0xB6: g.draw("8c802002042656 505c 2252 2454")  # Pilcrow
    elif code == 0xB7: g.draw("3656 3757")  # Middle dot
    elif code == 0xB8: g.draw("405234", 12.0, 0.625)  # Cedilla
    elif code == 0xB9: g.draw("214046 2666")  # Superscript 1
    elif code == 0xBA: g.draw("305061655636252130 2969")  # Masculine ordinal
    elif code == 0xBB: g.draw("04370a 54875a")  # Right guillemet
    elif code == 0xBC: g.draw("011015 701c 775a8a 777c")  # 1/4
    elif code == 0xBD: g.draw("011015 701c 586777885c8c")  # 1/2
    elif code == 0xBE: g.draw("00201223241505 701c 775a8a 777c")  # 3/4
    elif code == 0xBF: g.draw("40 444626080a2c6c8a")  # Inverted ?
    elif code == 0xC6: g.draw("0c022080 404c8c 0686")  # AE
    elif code == 0xD0: g.draw("2060828a6c2c20 0656")  # Eth
    elif code == 0xD7: g.draw("1379 7319")  # Multiplication
    elif code == 0xD8: g.draw("216183896b2b090321 0c80")  # O with stroke
    elif code == 0xDE: g.draw("000c 036385876909")  # Thorn
    elif code == 0xDF: g.draw("0c022050727346898a6c4c")  # Sharp s
    elif code == 0xE6: g.draw("0434454b3c1c0b09188885745445 4b5c8c")  # ae
    elif code == 0xF0: g.draw("2666888a6c2c0a0826 306388 3371")  # eth
    elif code == 0xF7: g.draw("0686 42 4a")  # Division
    elif code == 0xF8: g.draw("2464868a6c2c0a0624 0d83")  # o with stroke
    elif code == 0xFE: g.draw("000d 046486886a0a")  # thorn
