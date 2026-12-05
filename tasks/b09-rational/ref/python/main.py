import sys
from math import gcd


def norm(tok):
    n, d = map(int, tok.split("/"))
    g = gcd(n, d)
    return (-n // g, -d // g) if d < 0 else (n // g, d // g)


def add(a, b, c, d):
    g = gcd(b, d)
    t = a * (d // g) + c * (b // g)
    h = gcd(t, g)
    return t // h, b // g * (d // h)


def mul(a, b, c, d):
    g1, g2 = gcd(a, d), gcd(c, b)
    return a // g1 * (c // g2), b // g2 * (d // g1)


def run(op, args):
    a, b = norm(args[0])
    if op == "floor":
        return str(a // b)
    if op == "cf":
        qs = []
        while b:
            qs.append(str(a // b))
            a, b = b, a % b
        return f"[{qs[0]}; {', '.join(qs[1:])}]" if len(qs) > 1 else f"[{qs[0]}]"
    c, d = norm(args[1])
    if op == "div":
        if c == 0:
            return "division by zero"
        n, m = mul(a, b, d if c > 0 else -d, abs(c))
    elif op == "mul":
        n, m = mul(a, b, c, d)
    else:
        n, m = add(a, b, c if op == "add" else -c, d)
    if op == "cmp":
        return "<" if n < 0 else ">" if n > 0 else "="
    return f"{n}/{m}"


lines = sys.stdin.read().split("\n")
out = []
for line in lines[1:int(lines[0]) + 1]:
    op, *args = line.split()
    out.append(run(op, args))
print("\n".join(out))
