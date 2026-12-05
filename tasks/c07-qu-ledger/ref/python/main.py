import sys

import quant


def fmt(q):
    return f"{q.amount} {q.unit}"


def total(client, unit):
    acc, n, after = client.@@qu_make(«0, unit»), 0, ""
    while True:
        page = client.@@qu_registers(«"", after, 100»)
        for reg in page:
            try:
                v = client.@@qu_convert(«client.@@qu_load(«reg»), unit, "nearest"»)
            except quant.Mismatch:
                continue
            acc = client.@@qu_add(«acc, v»)
            n += 1
        if len(page) < 100:
            break
        after = page[-1]
    return f"total {fmt(acc)} over {n} registers"


def run(client, f):
    cmd = f[0]
    if cmd in ("set", "add", "sub"):
        reg, q = f[1], client.@@qu_parse(«f"{f[2]} {f[3]}"»)
        if cmd == "set":
            client.@@qu_store(«reg, q»)
            return f"{reg} = {fmt(q)}"
        if cmd == "sub":
            return f"{reg} = {fmt(client.@@qu_withdraw(«reg, q»))}"
        try:
            return f"{reg} = {fmt(client.@@qu_deposit(«reg, q»))}"
        except quant.NotFound:
            client.@@qu_store(«reg, q»)
            return f"{reg} = {fmt(q)}"
    if cmd == "in":
        return f"{f[1]} = {fmt(client.@@qu_rebase(«f[1], f[2], f[3]»))}"
    if cmd == "scale":
        q = client.@@qu_scale(«client.@@qu_load(«f[1]»), int(f[2]), int(f[3]), f[4]»)
        client.@@qu_store(«f[1], q»)
        return f"{f[1]} = {fmt(q)}"
    if cmd == "drop":
        client.@@qu_clear(«f[1]»)
        return f"{f[1]} dropped"
    if cmd == "seal":
        client.@@qu_seal(«f[1]»)
        return f"{f[1]} sealed"
    if cmd == "unseal":
        client.@@qu_unseal(«f[1]»)
        return f"{f[1]} unsealed"
    if cmd == "unit":
        client.@@qu_define_unit(«f[1], f[4], int(f[2]), int(f[3])»)
        num, den = client.@@qu_factor(«f[1]»)
        base = client.@@qu_base_unit(«client.@@qu_dimension_of(«f[1]»)»)
        return f"{f[1]} = {num}/{den} {base}"
    if cmd == "dim":
        client.@@qu_define_dimension(«f[1], f[2]»)
        return f"{f[1]} base {f[2]}"
    if cmd == "forget":
        client.@@qu_remove_unit(«f[1]»)
        return f"{f[1]} forgotten"
    if cmd == "total":
        return total(client, f[1])
    return "\n".join(f"{d} {client.@@qu_base_unit(«d»)} {len(client.@@qu_units(«d»))}" for d in client.@@qu_dimensions())


def main():
    client = quant.connect()
    out = []
    for line in sys.stdin.read().splitlines():
        try:
            out.append(run(client, line.split(" ")))
        except quant.Error as e:
            out.append(e.kind)
    sys.stdout.write("".join(x + "\n" for x in out))


main()
