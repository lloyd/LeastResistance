import sys

# Bytes, not text: text-mode stdin would translate CR LF and lone CR.
data = sys.stdin.buffer.read()
n = len(data)


class Fail(Exception):
    def __init__(self, i, msg):
        line = data.count(b"\n", 0, i) + 1
        col = i - data.rfind(b"\n", 0, i)
        super().__init__(f"error at line {line}, column {col}: {msg}")


def encode(field, alone):
    if (alone and not field) or any(c in field for c in b',"\r\n'):
        return b'"' + field.replace(b'"', b'""') + b'"'
    return field


def parse():
    out, i, width = [], 0, None
    while i < n:
        start, fields = i, []
        while True:
            if data[i] == 34:
                q, i, parts = i, i + 1, []
                while True:
                    j = data.find(b'"', i)
                    if j < 0:
                        raise Fail(q, "unterminated quoted field")
                    parts.append(data[i:j])
                    i = j + 1
                    if data[i:i + 1] != b'"':
                        break
                    parts.append(b'"')
                    i += 1
                if data[i:i + 1] not in (b",", b"\n") and data[i:i + 2] != b"\r\n":
                    raise Fail(i, "expected comma or line break after closing quote")
                field = b"".join(parts)
            else:
                j = i
                while data[j] not in b',\n\r"':
                    j += 1
                if data[j] == 34:
                    raise Fail(j, "quote in unquoted field")
                if data[j] == 13 and data[j + 1] != 10:
                    raise Fail(j, "bare CR")
                field, i = data[i:j], j
            fields.append(field)
            i += 1
            if data[i - 1] != 44:
                i += data[i - 1] == 13
                break
        if width is None:
            width = len(fields)
        elif len(fields) != width:
            raise Fail(start, f"expected {width} fields, found {len(fields)}")
        out.append(b",".join(encode(f, len(fields) == 1) for f in fields))
    return b"\n".join(out) + b"\n"


try:
    sys.stdout.buffer.write(parse())
except Fail as e:
    print(e)
