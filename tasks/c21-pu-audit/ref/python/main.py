import sys

import pulse

PAGE = 100


def count_events(read, sub):
    after, n = 0, 0
    while True:
        page = read(sub, after, PAGE)
        n += len(page)
        if len(page) < PAGE:
            return n
        after = page[-1].id


def main():
    client = pulse.connect()
    on = {}
    for sub in client.@@pu_subscriptions():
        on.setdefault(client.@@pu_target(«sub»), []).append(sub)
    seen = {}
    names = None

    def read_pending(sub, after, limit):
        return client.@@pu_pending(«sub, after, limit»)

    def read_dead(sub, after, limit):
        return client.@@pu_dead_letters(«sub, after, limit»)

    def read_backlog(sub, after, limit):
        return client.@@pu_backlog(«sub, after, limit»)

    def report(name):
        if name in seen:
            return seen[name]
        try:
            kind = client.@@pu_kind(«name»)
        except pulse.NotFound:
            lines = [f"{name} missing"]
        except pulse.Invalid:
            lines = [f"{name} invalid"]
        else:
            head = f"{name} {kind}"
            if kind != "source":
                head += " from " + " ".join(client.@@pu_parents(«name»))
            lines = [f"{head} emitted {client.@@pu_emitted(«name»)}"]
            if kind == "source":
                start = 0
                while True:
                    page = client.@@pu_scheduled(«name, start, PAGE»)
                    start += len(page)
                    if len(page) < PAGE:
                        break
                lines.append(f"  scheduled {start}")
            for sub in on.get(name, []):
                p = count_events(read_pending, sub)
                d = count_events(read_dead, sub)
                b = count_events(read_backlog, sub)
                lines.append(f"  sub {sub} pending {p} dead {d} backlog {b}")
        seen[name] = lines
        return lines

    out = []
    for line in sys.stdin.read().splitlines():
        q = line.strip()
        if q == "*":
            if names is None:
                names = client.@@pu_streams()
            for name in names:
                out += report(name)
        elif q:
            out += report(q)
    sys.stdout.write("".join(x + "\n" for x in out))


main()
