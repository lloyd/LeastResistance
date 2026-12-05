import sys

import cronicle

ATTEMPTS = 3
REASONS = [(cronicle.Invalid, "invalid"), (cronicle.NotFound, "missing"), (cronicle.Blocked, "blocked"),
           (cronicle.Conflict, "taken"), (cronicle.Refused, "refused")]


def write(op, attempts):
    for k in range(attempts):
        try:
            return op()
        except cronicle.Refused:
            if k == attempts - 1:
                raise


def step(client, f, done):
    start = client.@@cr_stamp(«client.@@cr_parse_date(«f[2]»), client.@@cr_parse_time(«f[3]»)»)
    if f[0] == "book":
        res, length, who = f[1], int(f[4]), f[5]
        bid = write(lambda: client.@@cr_book(«res, start, start + length, who»), ATTEMPTS)
        done.append((bid, None))
        return f"#{bid}"
    bid = int(f[1])
    old = client.@@cr_booking(«bid»).start
    write(lambda: client.@@cr_move(«bid, start»), ATTEMPTS)
    done.append((bid, old))
    return f"~{bid}"


def undo(client, done):
    for bid, old in reversed(done):
        if old is None:
            client.@@cr_cancel(«bid»)
            continue
        while True:
            try:
                client.@@cr_move(«bid, old»)
                break
            except cronicle.Refused:
                pass


def batch(client, n, steps):
    done, words = [], []
    for k, f in enumerate(steps, 1):
        try:
            words.append(step(client, f, done))
        except cronicle.Error as e:
            reason = next((text for kind, text in REASONS if isinstance(e, kind)), None)
            if reason is None:
                raise
            undo(client, done)
            return f"batch {n} failed at step {k}: {reason}"
    return f"batch {n} ok: " + " ".join(words)


def main():
    client = cronicle.connect()
    out, steps = [], None
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if f == ["batch"]:
            steps = []
        elif f == ["end"] and steps is not None:
            out.append(batch(client, len(out) + 1, steps))
            steps = None
        elif steps is not None and f:
            steps.append(f)
    sys.stdout.write("".join(x + "\n" for x in out))


main()
