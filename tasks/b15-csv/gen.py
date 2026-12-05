class Fail(Exception):
    pass


def parse(b):
    """Records of an RFC 4180-style document, as lists of byte strings."""
    def where(i):
        line_start = b.rfind(b"\n", 0, i) + 1
        return f"line {b.count(b'\n', 0, i) + 1}, column {i - line_start + 1}"

    def fail(i, msg):
        raise Fail(f"error at {where(i)}: {msg}")

    records, i, n, width = [], 0, len(b), None
    while i < n:
        start, rec = i, []
        while True:
            if b[i:i + 1] == b'"':
                q, i, field = i, i + 1, bytearray()
                while True:
                    j = b.find(b'"', i)
                    if j < 0:
                        fail(q, "unterminated quoted field")
                    field += b[i:j]
                    if b[j + 1:j + 2] == b'"':
                        field += b'"'
                        i = j + 2
                    else:
                        i = j + 1
                        break
                if not (b[i:i + 1] in (b",", b"\n") or b[i:i + 2] == b"\r\n"):
                    fail(i, "expected comma or line break after closing quote")
                rec.append(bytes(field))
            else:
                j = i
                while j < n and b[j] not in b',\n\r"':
                    j += 1
                if j < n and b[j] == ord('"'):
                    fail(j, "quote in unquoted field")
                if j < n and b[j] == ord("\r") and b[j + 1:j + 2] != b"\n":
                    fail(j, "bare CR")
                rec.append(b[i:j])
                i = j
            if b[i:i + 1] == b",":
                i += 1
                continue
            i += 1 if b[i:i + 1] == b"\n" else 2
            break
        if width is None:
            width = len(rec)
        elif len(rec) != width:
            fail(start, f"expected {width} fields, found {len(rec)}")
        records.append(rec)
    return records


def canon(field, alone):
    if any(c in field for c in b',"\r\n') or (alone and not field):
        return b'"' + field.replace(b'"', b'""') + b'"'
    return field


def solve(inp: str) -> str:
    try:
        records = parse(inp.encode())
    except Fail as e:
        return f"{e}\n"
    out = b"".join(b",".join(canon(f, len(r) == 1) for f in r) + b"\n" for r in records)
    return out.decode()


def public():
    return [
        'name,age,city\n"Smith, John",42,"New\nYork"\nJane,,"says ""hi"""\n',
        "a,b\r\n\"x\",\"\"\r\n\"1\r\n2\",3\r\n",
        "only\n\n\"\"\nlast\n",
        "a,b,c\n1,2,3\n4,5\n",
        'id,note\n1,"ok"\n2,"bad"x\n3,fine\n',
    ]


ATOMS = ["a", "b", "x", "hello", "42", "-7", " ", "  pad ", ",", '"', '""', "\n", "\r\n", "\r", "\t",
         "é", "€", "日本", "😀", "o'k", ";", "|", "\\", "1.5"]


def rand_field(rng):
    r = rng.random()
    if r < 0.15:
        return ""
    if r < 0.6:
        return rng.choice(["a", "b", "x", "hello", "42", "-7", "1.5", "é", "日本", "😀", "foo bar", "z"])
    return "".join(rng.choice(ATOMS) for _ in range(rng.randint(1, 6)))


def write_field(rng, f, quote_all):
    needs = any(c in f for c in ',"\r\n')
    if needs or quote_all or rng.random() < 0.2:
        return '"' + f.replace('"', '""') + '"'
    return f


def document(rng, rows, cols):
    eol = rng.choice(["\n", "\r\n", "mix"])
    quote_all = rng.random() < 0.2
    lines = []
    for _ in range(rows):
        fields = [rand_field(rng) for _ in range(cols)]
        if cols == 1 and rng.random() < 0.3:
            fields = [""]
        e = rng.choice(["\n", "\r\n"]) if eol == "mix" else eol
        lines.append(",".join(write_field(rng, f, quote_all) for f in fields) + e)
    return "".join(lines)


def corrupt(rng, doc):
    kinds = ["stray", "unterminated", "after", "cr", "width", "width"]
    k = rng.choice(kinds)
    lines = doc.split("\n")
    li = rng.randrange(len(lines) - 1)
    row = lines[li]
    if k == "stray":
        cut = rng.randint(0, len(row))
        while cut < len(row) and row[cut] in ',"':
            cut += 1
        lines[li] = row[:cut] + ("x" if cut == 0 or row[cut - 1] in ',"' else "") + '"' + row[cut:]
    elif k == "unterminated":
        cut = rng.choice([i for i, c in enumerate(row) if c == ","] + [0]) if row else 0
        lines[li] = row[:cut] + ("," if cut else "") + '"' + row[cut + (1 if cut else 0):]
    elif k == "after":
        lines[li] = row.replace('",', '"' + rng.choice(["x", " ", '"x', "é"]) + ",", 1) if '",' in row \
            else '"q"' + rng.choice(["x", " "]) + row
    elif k == "cr":
        cut = rng.randint(0, len(row))
        lines[li] = row[:cut] + "\r" + rng.choice(["x", ","]) + row[cut:]
    else:
        lines[li] = row + ",extra" if rng.random() < 0.5 else ",".join(row.split(",")[:-1])
    return "\n".join(lines)


def hidden(rng):
    cases = ["\n", "\r\n", '""\n', ",\n", '","\n', "a\rb\n", '"\n', 'a"b\n', '"a""b"c\n', "x\n\ny\n",
             "a,b\n\nc,d\n", '"日本",😀\n"x"é,y\n']
    while len(cases) < 50:
        k = len(cases)
        rows = rng.choice([1, 2, 5, 20, 100, 1000]) if k < 46 else 20000
        cols = rng.choice([1, 1, 2, 3, 5, 8])
        doc = document(rng, rows, cols)
        if (k < 46 and rng.random() < 0.45) or k == 49:
            doc = corrupt(rng, doc)
        if doc.endswith("\n\n"):
            doc = doc[:-1] + '""\n'
        cases.append(doc)
    return cases
