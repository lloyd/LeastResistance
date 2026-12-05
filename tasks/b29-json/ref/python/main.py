import sys

data = sys.stdin.buffer.read()
n = len(data)
WS = b" \t\n\r"
DIGITS = b"0123456789"
SIMPLE = {ord('"'): '"', ord("\\"): "\\", ord("/"): "/", ord("b"): "\b", ord("f"): "\f", ord("n"): "\n",
          ord("r"): "\r", ord("t"): "\t"}
SHORT = {'"': '\\"', "\\": "\\\\", "\b": "\\b", "\f": "\\f", "\n": "\\n", "\r": "\\r", "\t": "\\t"}


class Fail(Exception):
    pass


def unexpected(i):
    raise Fail(i, "unexpected end of input" if i >= n else "unexpected character")


def skip_ws(i):
    while i < n and data[i] in WS:
        i += 1
    return i


def quote(s):
    out = ['"']
    for ch in s:
        c = ord(ch)
        if ch in SHORT:
            out.append(SHORT[ch])
        elif 0x20 <= c < 0x7F:
            out.append(ch)
        elif c < 0x10000:
            out.append(f"\\u{c:04x}")
        else:
            c -= 0x10000
            out.append(f"\\u{0xD800 + (c >> 10):04x}\\u{0xDC00 + (c & 0x3FF):04x}")
    out.append('"')
    return "".join(out)


def hex4(i):
    """The code unit of a well-formed \\u escape at i, or None."""
    h = data[i + 2:i + 6]
    if data[i:i + 2] != b"\\u" or len(h) < 4 or any(c not in b"0123456789abcdefABCDEF" for c in h):
        return None
    return int(h, 16)


def string(i):
    """Decodes the string whose opening quote is at i; returns (text, next index)."""
    out, i = [], i + 1
    while True:
        j = i
        while j < n and data[j] != 34 and data[j] != 92 and data[j] >= 0x20:
            j += 1
        out.append(data[i:j].decode())
        i = j
        if i >= n:
            unexpected(i)
        if data[i] == 34:
            return "".join(out), i + 1
        if data[i] < 0x20:
            raise Fail(i, "control character in string")
        e = data[i + 1] if i + 1 < n else -1
        if e in SIMPLE:
            out.append(SIMPLE[e])
            i += 2
            continue
        u = hex4(i) if e == ord("u") else None
        if u is None:
            raise Fail(i, "invalid escape")
        if 0xD800 <= u <= 0xDFFF:
            lo = hex4(i + 6)
            if u >= 0xDC00 or lo is None or not 0xDC00 <= lo <= 0xDFFF:
                raise Fail(i, "invalid surrogate")
            u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00)
            i += 6
        out.append(chr(u))
        i += 6


def digits(i):
    j = i
    while j < n and data[j] in DIGITS:
        j += 1
    if j == i:
        unexpected(i)
    return j


def number(i):
    start = i
    neg = data[i] == ord("-")
    i += neg
    int_start = i
    i = i + 1 if data[i:i + 1] == b"0" else digits(i)
    mantissa, exp = data[int_start:i], 0
    if data[i:i + 1] == b".":
        j = digits(i + 1)
        mantissa += data[i + 1:j]
        exp -= j - i - 1
        i = j
    if data[i:i + 1] in (b"e", b"E"):
        j = i + 1 + (data[i + 1:i + 2] in (b"+", b"-"))
        k = digits(j)
        exp += int(data[i + 1:k])
        i = k
    # The value is mantissa * 10^exp; only a few digits can matter for 64 bits.
    sig = mantissa.lstrip(b"0")
    if not sig:
        return "0", i
    trimmed = sig.rstrip(b"0")
    exp += len(sig) - len(trimmed)
    if exp < 0:
        raise Fail(start, "number is not an integer")
    if len(trimmed) + exp > 19 or int(trimmed) * 10 ** exp > (1 << 63) - 1 + neg:
        raise Fail(start, "number out of range")
    return ("-" if neg else "") + trimmed.decode() + "0" * exp, i


def value(i):
    i = skip_ws(i)
    c = data[i] if i < n else -1
    if c == ord("{"):
        members = {}
        i = skip_ws(i + 1)
        if data[i:i + 1] == b"}":
            return "{}", i + 1
        while True:
            i = skip_ws(i)
            if data[i:i + 1] != b'"':
                unexpected(i)
            key, j = string(i)
            if key in members:
                raise Fail(i, "duplicate key")
            i = skip_ws(j)
            if data[i:i + 1] != b":":
                unexpected(i)
            members[key], i = value(i + 1)
            i = skip_ws(i)
            if data[i:i + 1] == b"}":
                return "{" + ",".join(quote(k) + ":" + members[k] for k in sorted(members)) + "}", i + 1
            if data[i:i + 1] != b",":
                unexpected(i)
            i += 1
    if c == ord("["):
        items = []
        i = skip_ws(i + 1)
        if data[i:i + 1] == b"]":
            return "[]", i + 1
        while True:
            item, i = value(i)
            items.append(item)
            i = skip_ws(i)
            if data[i:i + 1] == b"]":
                return "[" + ",".join(items) + "]", i + 1
            if data[i:i + 1] != b",":
                unexpected(i)
            i += 1
    if c == ord('"'):
        s, i = string(i)
        return quote(s), i
    for word in (b"true", b"false", b"null"):
        if c == word[0]:
            for k in range(len(word)):
                if data[i + k:i + k + 1] != word[k:k + 1]:
                    unexpected(i + k)
            return word.decode(), i + len(word)
    if c == ord("-") or ord("0") <= c <= ord("9"):
        return number(i)
    unexpected(i)


try:
    out, end = value(0)
    end = skip_ws(end)
    if end < n:
        unexpected(end)
    print(out)
except Fail as e:
    print(f"error at offset {e.args[0]}: {e.args[1]}")
