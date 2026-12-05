import re
import string


def encode(s):
    return "".join(f"{len(m.group(0))}{m.group(1)}" for m in re.finditer(r"([A-Za-z])\1*", s))


def decode(t):
    return "".join(ch * int(n) for n, ch in re.findall(r"(\d+)([A-Za-z])", t))


def solve(inp: str) -> str:
    lines = inp.split("\n")
    out = []
    for line in lines[1:1 + int(lines[0])]:
        op, arg = line.split(" ")
        out.append(encode(arg) if op == "E" else decode(arg))
    return "\n".join(out) + "\n"


def fmt(ops):
    return f"{len(ops)}\n" + "".join(f"{op} {a}\n" for op, a in ops)


def public():
    return [fmt([("E", "aaab"), ("D", "3a1b")]), fmt([("E", "aAaa"), ("D", "2a3a"), ("D", "12Z")]),
            fmt([("E", "x")]), fmt([("E", "zzzzzzzzzzzz"), ("D", "1a1b1c")]), fmt([("D", "10b"), ("E", "bbbbbbbbbb")])]


def rand_runs(rng, alphabet, max_len):
    s = []
    while len(s) < max_len:
        s += rng.choice(alphabet) * rng.choice([1, 1, 2, 3, 9, 10, 11, 99, 100, 250])
    return "".join(s[:max_len])


def rand_encoding(rng, alphabet, budget):
    groups, total = [], 0
    while True:
        n = rng.choice([1, 2, 9, 10, 11, 99, 100, 101, 999, 1000, 4096])
        if groups and total + n > budget:
            break
        groups.append(f"{n}{rng.choice(alphabet)}")
        total += n
        if rng.random() < 0.1:
            break
    return "".join(groups)


def hidden(rng):
    letters = string.ascii_letters
    cases = [fmt([("E", "a" * 1000)]), fmt([("D", "100000q")]), fmt([("E", letters[:52] * 19 + "ab")])]
    for i in range(37):
        ops = []
        for _ in range(rng.randint(1, 1000 if i > 30 else 40)):
            alphabet = rng.choice(["ab", "aA", letters, "xyz"])
            if rng.random() < 0.5:
                ops.append(("E", rand_runs(rng, alphabet, rng.randint(1, 1000))))
            else:
                ops.append(("D", rand_encoding(rng, alphabet, 99)))
        cases.append(fmt(ops))
    return cases
