import sys

M = 1000003
ADD, MUL, SUB, MAX, MIN = range(5)
OPS = {b"+": ADD, b"*": MUL, b"-": SUB, b"max": MAX, b"min": MIN}


def fold(op, acc, v):
    if op == ADD:
        return (acc + v) % M
    if op == MUL:
        return acc * v % M
    if op == SUB:
        return (acc - v) % M
    if op == MAX:
        return acc if acc > v else v
    return acc if acc < v else v


def evaluate(line):
    # Nesting reaches hundreds of thousands of levels, far past the recursion
    # limit, so open expressions live on explicit stacks.
    ops, accs, counts = [], [], []
    result = 0
    for tok in line.split():
        if tok[0] == 40:
            ops.append(OPS[tok[1:]])
            accs.append(0)
            counts.append(0)
            continue
        num = tok.rstrip(b")")
        v = int(num)
        closes = len(tok) - len(num)
        while True:
            if not ops:
                result = v
                break
            if counts[-1] == 0:
                accs[-1] = v
            else:
                accs[-1] = fold(ops[-1], accs[-1], v)
            counts[-1] += 1
            if closes == 0:
                break
            closes -= 1
            op, v, n = ops.pop(), accs.pop(), counts.pop()
            if op == SUB and n == 1:
                v = (M - v) % M
    return result


def main():
    lines = sys.stdin.buffer.read().split(b"\n")
    t = int(lines[0])
    sys.stdout.write("".join(f"{evaluate(lines[1 + k])}\n" for k in range(t)))


main()
