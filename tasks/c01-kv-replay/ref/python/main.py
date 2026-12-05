import sys

import kvtape


def main():
    lines = sys.stdin.read().splitlines()
    tape = lines[0].split()[1]
    client = kvtape.connect()
    out = []
    try:
        client.@@open(«tape»)
    except kvtape.NotFound:
        client.@@create(«tape»)
        out.append(f"created {tape}")
    for line in lines[1:]:
        f = line.split()
        if not f:
            continue
        try:
            if f[0] == "set":
                out.append(str(client.@@put(«tape, f[1], int(f[2])»)))
            elif f[0] == "get":
                out.append(str(client.@@get(«tape, f[1]»)))
            elif f[0] == "del":
                out.append(str(client.@@remove(«tape, f[1]»)))
            elif f[0] == "has":
                out.append("yes" if client.@@contains(«tape, f[1]») else "no")
            elif f[0] == "count":
                out.append(str(client.@@size(«tape»)))
            elif f[0] == "list":
                prefix = f[1] if len(f) > 1 else ""
                after, n = "", 0
                while True:
                    page = client.@@scan(«tape, prefix, after, 100»)
                    out.extend(f"{k} {v}" for k, v in page)
                    n += len(page)
                    if len(page) < 100:
                        break
                    after = page[-1][0]
                out.append(f"listed {n}")
            elif f[0] == "compact":
                out.append(f"dropped {client.@@compact(«tape»)}")
        except kvtape.NotFound:
            out.append("missing")
        except kvtape.Invalid:
            out.append("invalid")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
