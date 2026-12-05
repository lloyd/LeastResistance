import sys

import kvtape


def read_all(client, tape, prefix):
    rows, after = [], ""
    while True:
        page = client.@@scan(«tape, prefix, after, 100»)
        rows += page
        if len(page) < 100:
            return rows
        after = page[-1][0]


def merged(rule, cur, new):
    if rule == "keep":
        return cur
    if rule == "take":
        return new
    if rule == "sum":
        return cur + new
    return max(cur, new)


def job(client, f, out):
    cmd, src, dst, rule = f[:4]
    prefix = f[4] if len(f) > 4 else ""
    try:
        rows = read_all(client, src, prefix)
    except kvtape.NotFound:
        out.append(f"{src} missing")
        return
    except kvtape.Invalid:
        out.append(f"{src} invalid")
        return
    try:
        have = dict(read_all(client, dst, prefix))
    except kvtape.NotFound:
        client.@@create(«dst»)
        out.append(f"created {dst}")
        have = {}
    except kvtape.Invalid:
        out.append(f"{dst} invalid")
        return
    added = updated = same = 0
    taken = []
    for k, v in rows:
        if k not in have:
            client.@@put(«dst, k, v»)
            added += 1
        else:
            new = merged(rule, have[k], v)
            if new == have[k]:
                same += 1
            else:
                try:
                    client.@@put(«dst, k, new»)
                except kvtape.Invalid:
                    continue
                updated += 1
        taken.append(k)
    dropped = client.@@compact(«dst») if added + updated else 0
    text = (f"{cmd} {src} {dst} added {added} updated {updated} unchanged {same} "
            f"rejected {len(rows) - len(taken)} dropped {dropped}")
    if cmd == "drain":
        for k in taken:
            client.@@remove(«src, k»)
        text += f" cleared {client.@@compact(«src») if taken else 0}"
    out.append(text)


def main():
    client = kvtape.connect()
    out = []
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if f:
            job(client, f, out)
    sys.stdout.write("".join(x + "\n" for x in out))


main()
