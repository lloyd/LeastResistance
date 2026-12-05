import sys

M = (1 << 64) - 1


def signed(x):
    return x - (1 << 64) if x >> 63 else x


def tdiv(a, b):
    # Python's // floors, so truncation is built from the magnitudes.
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


def fits(x):
    return -(1 << 63) <= x < (1 << 63)


OPS = {
    "add": lambda a, b, sa, sb: a + b,
    "sub": lambda a, b, sa, sb: a - b,
    "mul": lambda a, b, sa, sb: a * b,
    "div": lambda a, b, sa, sb: tdiv(sa, sb),
    "mod": lambda a, b, sa, sb: sa - sb * tdiv(sa, sb),
    "fdiv": lambda a, b, sa, sb: sa // sb,
    "fmod": lambda a, b, sa, sb: sa % sb,
    "udiv": lambda a, b, sa, sb: a // b,
    "umod": lambda a, b, sa, sb: a % b,
    "and": lambda a, b, sa, sb: a & b,
    "or": lambda a, b, sa, sb: a | b,
    "xor": lambda a, b, sa, sb: a ^ b,
    "shl": lambda a, b, sa, sb: a << (b & 63),
    "shr": lambda a, b, sa, sb: a >> (b & 63),
    "sar": lambda a, b, sa, sb: sa >> (b & 63),
    "rotl": lambda a, b, sa, sb: (a << (b & 63)) | (a >> (64 - (b & 63))),
    "lt": lambda a, b, sa, sb: int(sa < sb),
    "ult": lambda a, b, sa, sb: int(a < b),
    "mulhu": lambda a, b, sa, sb: (a * b) >> 64,
    "mulhs": lambda a, b, sa, sb: (sa * sb) >> 64,
    "addv": lambda a, b, sa, sb: int(not fits(sa + sb)),
    "subv": lambda a, b, sa, sb: int(not fits(sa - sb)),
    "mulv": lambda a, b, sa, sb: int(not fits(sa * sb)),
}
DIVS = {"div", "mod", "fdiv", "fmod", "udiv", "umod"}


def run(line):
    st = []
    for tok in line.split(" "):
        f = OPS.get(tok)
        if f:
            b = st.pop()
            a = st.pop()
            if b == 0 and tok in DIVS:
                return "error"
            st.append(f(a, b, signed(a), signed(b)) & M)
        elif tok == "neg":
            st.append(-st.pop() & M)
        elif tok == "not":
            st.append(~st.pop() & M)
        elif tok == "dup":
            st.append(st[-1])
        elif tok == "drop":
            st.pop()
        elif tok == "swap":
            st[-1], st[-2] = st[-2], st[-1]
        elif tok == "over":
            st.append(st[-2])
        elif tok.startswith("0x"):
            st.append(int(tok[2:], 16))
        else:
            st.append(int(tok) & M)
    v = st[-1]
    return f"{signed(v)} {v} {v:016x}"


def main():
    lines = sys.stdin.read().split("\n")
    sys.stdout.write("".join(run(line) + "\n" for line in lines[1:1 + int(lines[0])]))


main()
