import sys

import pulse

PAGE = 100


def main():
    lines = [ln.split() for ln in sys.stdin.read().splitlines() if ln.strip()]
    stream = lines[0][1]
    flaky = {int(f[1]): int(f[2]) for f in lines if f[0] == "flaky"}
    ticks = next(int(f[1]) for f in lines if f[0] == "run")
    rounds = next(int(f[1]) for f in lines if f[0] == "rounds")
    client = pulse.connect()
    out = []
    tries = {}
    handled = failed = 0
    top = None

    def handler(ev):
        nonlocal handled, failed, top
        tries[ev.id] = tries.get(ev.id, 0) + 1
        if tries[ev.id] <= flaky.get(ev.value, 0):
            failed += 1
            return False
        handled += 1
        top = ev.id if top is None else max(top, ev.id)
        return True

    try:
        sub = client.@@pu_subscribe(«stream, handler»)
    except pulse.Error as e:
        print(f"error {e.kind}")
        return
    out.append(f"watching {stream} as {sub}")
    emitted = client.@@pu_advance(«ticks»)
    out.append(f"run emitted {emitted} handled {handled} failed {failed}")
    left = failed
    for k in range(1, rounds + 1):
        if left == 0:
            break
        moved = client.@@pu_redrive(«sub»)
        left -= moved
        out.append(f"round {k} moved {moved} left {left}")
    if left > 0:
        after = 0
        while True:
            page = client.@@pu_dead_letters(«sub, after, PAGE»)
            out.extend(f"dead {e.id} {e.tick} {e.value}" for e in page)
            if len(page) < PAGE:
                break
            after = page[-1].id
        out.append(f"purged {client.@@pu_purge(«sub»)}")
    acked = client.@@pu_ack(«sub, top») if top is not None else 0
    out.append(f"acked {acked}")
    client.@@pu_unsubscribe(«sub»)
    out.append(f"closed {sub}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
