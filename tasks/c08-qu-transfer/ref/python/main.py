import sys

import quant


def apply(client, line):
    """Runs one batch; returns None, or (move number, kind) after rolling the batch back."""
    done = []
    for k, move in enumerate(line.split("; "), 1):
        src, dst, amount, unit = move.split(" ")
        q = quant.Quantity(int(amount), unit)
        try:
            client.@@qu_withdraw(«src, q»)
            done.append(("withdrew", src, q))
            client.@@qu_deposit(«dst, q»)
            done.append(("deposited", dst, q))
        except quant.Error as e:
            for step, reg, q in reversed(done):
                if step == "withdrew":
                    client.@@qu_deposit(«reg, q»)
                else:
                    client.@@qu_withdraw(«reg, q»)
            return k, e.kind
    return None


def main():
    client = quant.connect()
    out = []
    for n, line in enumerate(sys.stdin.read().splitlines(), 1):
        failed = apply(client, line)
        out.append(f"batch {n} ok" if failed is None else f"batch {n} failed at move {failed[0]}: {failed[1]}")
    after = ""
    while True:
        page = client.@@qu_registers(«"", after, 100»)
        for reg in page:
            q = client.@@qu_load(«reg»)
            out.append(f"{reg} = {q.amount} {q.unit}")
        if len(page) < 100:
            break
        after = page[-1]
    sys.stdout.write("".join(x + "\n" for x in out))


main()
