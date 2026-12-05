import sys

# Only A-Z fold: str.lower would also change É, İ and the Kelvin sign.
FOLD = bytes(b + 32 if 65 <= b <= 90 else b for b in range(256))

KEYS = {
    "s": lambda f: f.encode(),
    "i": lambda f: f.encode().translate(FOLD),
    "n": int,
    "f": float,
    "l": len,
}


def main():
    lines = sys.stdin.buffer.read().decode().split("\n")
    n = int(lines[0])
    recs = [(line, line.split("|")) for line in lines[2:2 + n]]
    # Python's sort is stable, also with reverse=True, so sorting by the least
    # significant key first leaves the most significant one in charge.
    for key in reversed(lines[1].split(",")):
        desc = key.endswith("-")
        key = key.rstrip("-")
        col, conv = int(key[:-1]) - 1, KEYS[key[-1]]
        recs.sort(key=lambda r, col=col, conv=conv: conv(r[1][col]), reverse=desc)
    sys.stdout.buffer.write("".join(line + "\n" for line, _ in recs).encode())


main()
