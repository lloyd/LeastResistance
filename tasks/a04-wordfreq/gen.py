import re
import string


def solve(inp: str) -> str:
    first, _, text = inp.partition("\n")
    k = int(first)
    counts = {}
    for w in re.findall(r"[A-Za-z]+", text):
        w = w.lower()
        counts[w] = counts.get(w, 0) + 1
    top = sorted(counts.items(), key=lambda kv: (-kv[1], kv[0]))[:k]
    return "".join(f"{w} {c}\n" for w, c in top)


def public():
    return ["2\nthe cat and the hat\n", "10\nDon't stop. DON'T!\n", "1\nb a B A c\n",
            "3\nx1y2z3\nX Y Z\n", "5\n  --hello--world--HELLO--\n\n"]


def text(rng, words, n, width):
    seps = [" ", " ", " ", ", ", ". ", "-", "'", "\n", "  ", "1", "_", "!? "]
    out = []
    for _ in range(n):
        w = rng.choice(words)
        r = rng.random()
        out.append(w.upper() if r < 0.1 else w.capitalize() if r < 0.3 else w)
        out.append(rng.choice(seps))
    s = "".join(out)
    s = "\n".join(s[i:i + width] for i in range(0, len(s), width))
    return s[:990000] + "\n"


def hidden(rng):
    letters = string.ascii_lowercase
    cases = []
    for i in range(40):
        vocab = rng.choice([3, 10, 100, 2000, 20000])
        words = list({"".join(rng.choice(letters[:rng.choice([2, 5, 26])]) for _ in range(rng.randint(1, 9)))
                      for _ in range(vocab)})
        n = rng.choice([1, 5, 50, 500, 5000]) if i < 37 else 150000
        k = rng.choice([1, 3, 10, 1000])
        cases.append(f"{k}\n" + text(rng, words, n, rng.choice([20, 80, 1000])))
    return cases
