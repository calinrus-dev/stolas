# UTF-8 of the text that the UI draws and edits. The fonts end at Latin-1, so a codepoint beyond it only has a length here:
# it draws one box, and the cursor steps over it whole.
comptime UTF8_NO_GLYPH: Int = 0xFFFD


@fieldwise_init
struct Utf8Char(TrivialRegisterPassable):
    """A codepoint up to U+00FF and the bytes it takes. The code of any other and of an invalid byte is UTF8_NO_GLYPH."""
    var code: Int
    var size: Int


@always_inline
def utf8_is_tail(byte: UInt8) -> Bool:
    """Whether a byte belongs to a codepoint that starts before it."""
    return (byte & 0xC0) == 0x80


def utf8_decode(ptr: Pointer[UInt8, ImmAnyOrigin], length: Int, at: Int) -> Utf8Char:
    """Reads the codepoint at byte `at`. Bytes of an invalid or truncated sequence come out one by one."""
    var lead = Int(ptr[unsafe_offset=at])
    if lead < 0x80:
        return Utf8Char(lead, 1)
    var size = 1
    if lead >= 0xC2 and lead <= 0xDF:
        size = 2
    elif lead >= 0xE0 and lead <= 0xEF:
        size = 3
    elif lead >= 0xF0 and lead <= 0xF4:
        size = 4
    if size == 1 or at + size > length:
        return Utf8Char(UTF8_NO_GLYPH, 1)
    for i in range(1, size):
        if not utf8_is_tail(ptr[unsafe_offset=at + i]):
            return Utf8Char(UTF8_NO_GLYPH, 1)
    if lead > 0xC3:
        return Utf8Char(UTF8_NO_GLYPH, size)
    return Utf8Char(((lead & 3) << 6) | Int(ptr[unsafe_offset=at + 1] & 0x3F), 2)


def utf8_fit(ptr: Pointer[UInt8, ImmAnyOrigin], length: Int, cap: Int) -> Int:
    """How many bytes of a text fit in `cap` without cutting a codepoint."""
    if length <= cap:
        return length
    var n = cap
    while n > 0 and utf8_is_tail(ptr[unsafe_offset=n]):
        n -= 1
    return n
