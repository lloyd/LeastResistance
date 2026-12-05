import sys

import pulse

TRIES = 3
EVERYTHING = 2**62


class Handler:
    def __init__(self):
        self.failed = 0

    def __call__(self, ev):
        if ev.value >= 0:
            return True
        self.failed += 1
        return False


def main():
    client = pulse.connect()
    on = {}
    for sub in client.@@pu_subscriptions():
        on.setdefault(client.@@pu_target(«sub»), []).append(sub)
    out = []

    def visit(name, kids, seen, order):
        seen.add(name)
        for child in kids:
            if child not in seen:
                visit(child, client.@@pu_children(«child»), seen, order)
        order.append(name)

    def clean(sub):
        skipped = client.@@pu_skip_backlog(«sub»)
        handler = Handler()
        client.@@pu_attach(«sub, handler»)
        moved = None
        for _ in range(TRIES):
            try:
                moved = client.@@pu_redrive(«sub»)
                break
            except pulse.Retryable:
                pass
        purged = client.@@pu_purge(«sub») if moved is None or handler.failed else 0
        acked = client.@@pu_ack(«sub, EVERYTHING»)
        client.@@pu_unsubscribe(«sub»)
        how = "stalled" if moved is None else f"redriven {moved}"
        return f"  sub {sub} skipped {skipped} {how} purged {purged} acked {acked}"

    for line in sys.stdin.read().splitlines():
        name = line.strip()
        if not name:
            continue
        try:
            kids = client.@@pu_children(«name»)
        except pulse.NotFound:
            out.append(f"{name} missing")
            continue
        except pulse.Invalid:
            out.append(f"{name} invalid")
            continue
        out.append(f"teardown {name}")
        order = []
        visit(name, kids, set(), order)
        for stream in order:
            for sub in on.get(stream, []):
                out.append(clean(sub))
            client.@@pu_drop_stream(«stream»)
            out.append(f"  dropped {stream}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
