def ascii_case(s, upper):
    lo, hi = ("a", "z") if upper else ("A", "Z")
    d = -32 if upper else 32
    return "".join(chr(ord(c) + d) if lo <= c <= hi else c for c in s)


def run(cmd):
    head, _, text = cmd.partition("\t")
    op, *args = head.split(" ")
    args = [int(a) for a in args]
    if op == "len":
        return f"{len(text.encode())} {len(text)} {len(text.encode('utf-16-le')) // 2}"
    if op == "rev":
        return text[::-1]
    if op in ("upper", "lower"):
        return ascii_case(text, op == "upper")
    if op == "sub":
        return text[args[0]:args[0] + args[1]]
    if op == "trunc":
        return text.encode()[:args[0]].decode("utf-8", "ignore")
    if op == "at":
        return f"U+{ord(text[args[0]]):04X}" if args[0] < len(text) else "none"
    if op == "pad":
        return "." * (args[0] - len(text)) + text
    if op == "find":
        needle, _, hay = text.partition("\t")
        return str(hay.find(needle))
    raise ValueError(op)


def solve(inp: str) -> str:
    lines = inp.split("\n")
    return "".join(run(c) + "\n" for c in lines[1:1 + int(lines[0])])


def fmt(cmds):
    """The last command always prints something, so no output ends in an empty line."""
    if cmds[-1].partition("\t")[0].split(" ")[0] not in ("len", "at", "find"):
        cmds = cmds + ["len\t" + cmds[-1].partition("\t")[2]]
    return f"{len(cmds)}\n" + "".join(c + "\n" for c in cmds)


EX1 = ["len\tnaïve café", "rev\tnaïve café", "upper\tnaïve café", "sub 2 4\tnaïve café", "at 2\tnaïve café",
       "at 10\tnaïve café"]
EX2 = ["len\tStraße 😀!", "lower\tStraße ÄÖÜ KELVIN K", "upper\tStraße ſ ı", "rev\tab😀cd", "trunc 3\t€uro",
       "trunc 2\t€uro", "pad 8\t😀😀"]
EX3 = ["find\t%d\tsum 100%d% of 100%", "find\t😀b\ta😀a😀b", "find\tx\tabc", "sub 1 2\t𝐀𝐁𝐂",
       "len\té́", "rev\tAéB", "pad 3\tlonger", "upper\t"]


def public():
    return [
        fmt(EX1),
        fmt(EX2),
        fmt(EX3),
        fmt(["len\t x\u0085y\u000cz", "rev\t x\u0085y", "at 1\t\U0010ffff﻿", "sub 0 100\tshort",
             "trunc 0\tabc", "find\t.\ta.b", "lower\tΣΙΣΥΦΟΣ İ", "upper\tǆ ﬁ"]),
        fmt(["len\t" + "日本語" * 50, "trunc 100\t" + "日本語" * 50, "at 149\t" + "日本語" * 50,
             "sub 3 0\tabcdef", "pad 5\té", "find\t(\t[(%.)]"]),
    ]


ASCII = [chr(c) for c in range(0x20, 0x7f)]
CTRL = ["\r", "\x00", "\x0b", "\x0c", "\x1c", "\x1d", "\x1e", "\x7f", "\t"]
WIDE = ["\u0085", " ", "ß", "é", "ü", "Ä", "İ", "ı", "ſ", "K", "ǅ", "ǆ",
        "σ", "ς", "Σ", "Ж", "ж", "́", "̀", "߿", "ࠀ", "日", "本", "﻿", "�", "￿",
        "퟿", "", " ", " ", "ﬁ", "€", "😀", "\U0001f468", "‍", "\U0001d400",
        "\U0010ffff", "\U00010000", "\U0001f1fa", "\U0001f1f8"]


def text(rng, n, wide=0.3, ctrl=0.03):
    out = []
    for _ in range(n):
        r = rng.random()
        if r < ctrl:
            out.append(rng.choice(CTRL))
        elif r < ctrl + wide:
            out.append(rng.choice(WIDE))
        else:
            out.append(rng.choice(ASCII))
    return "".join(out)


def command(rng, size):
    n = rng.choice([0, 1, 2, 5, 20, 100, size])
    t = text(rng, n, rng.choice([0.05, 0.3, 0.8]), rng.choice([0, 0.03, 0.1]))
    if rng.random() < 0.15:
        t += "\r"
    op = rng.choice(["len", "rev", "upper", "lower", "sub", "trunc", "at", "pad", "find"])
    t = t.replace("\t", " ") if op == "find" else t
    if op == "sub":
        i = rng.randint(0, len(t) + 2)
        return f"sub {i} {rng.randint(0, len(t) + 2)}\t{t}"
    if op == "trunc":
        return f"trunc {rng.randint(0, len(t.encode()) + 2)}\t{t}"
    if op == "at":
        return f"at {rng.randint(0, len(t) + 1)}\t{t}"
    if op == "pad":
        return f"pad {rng.randint(0, len(t) + 10)}\t{t}"
    if op == "find":
        if t and rng.random() < 0.7:
            i = rng.randrange(len(t))
            needle = t[i:i + rng.randint(1, 4)]
        else:
            needle = text(rng, rng.randint(1, 3), 0.5, 0) + rng.choice(["", "%", ".", "-", "(", "[", "*", "😀"])
        return f"find\t{needle}\t{t}"
    return f"{op}\t{t}"


def hidden(rng):
    cases = []
    for i in range(45):
        if i < 38:
            cases.append(fmt([command(rng, rng.choice([300, 2000])) for _ in range(rng.choice([5, 50, 400]))]))
        elif i < 42:
            cases.append(fmt([command(rng, 2000) for _ in range(rng.choice([1000, 2000]))]))
        else:
            # Lines longer than 64 KiB, past the default line limit of some readers.
            cases.append(fmt([command(rng, 50000) for _ in range(10)] +
                             [rng.choice(["len", "rev", "upper", "trunc 150001", "at 99999", "pad 120000"]) + "\t"
                              + text(rng, 100000, 0.3, 0.02) for _ in range(6)]))
    return cases
