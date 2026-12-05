import sys

import pulse


def main():
    client = pulse.connect()
    out = []
    last = {}
    mine = []

    def make_watcher(box):
        def watcher(ev):
            out.append(f"got {box[0]} {ev.id} {ev.tick} {ev.value}")
            last[box[0]] = ev.id
            return True
        return watcher

    for line in sys.stdin.read().splitlines():
        f = line.split()
        if not f:
            continue
        op, a = f[0], f[1:]
        try:
            if op == "source":
                client.@@pu_open_source(«a[0]»)
                out.append("ok")
            elif op == "map":
                client.@@pu_map(«a[0], a[1], int(a[2]), int(a[3])»)
                out.append("ok")
            elif op == "filter":
                client.@@pu_filter(«a[0], a[1], int(a[2]), int(a[3])»)
                out.append("ok")
            elif op == "window":
                client.@@pu_window(«a[0], a[1], int(a[2])»)
                out.append("ok")
            elif op == "debounce":
                client.@@pu_debounce(«a[0], a[1], int(a[2])»)
                out.append("ok")
            elif op == "merge":
                client.@@pu_merge(«a[0], a[1], a[2]»)
                out.append("ok")
            elif op == "watch":
                box = [0]
                watcher = make_watcher(box)
                box[0] = client.@@pu_subscribe(«a[0], watcher»)
                mine.append(box[0])
                out.append(f"watching {a[0]} as {box[0]}")
            elif op == "publish":
                out.append(f"published {client.@@pu_publish(«a[0], int(a[1])»)}")
            elif op == "run":
                out.append(f"emitted {client.@@pu_advance(«int(a[0])»)}")
        except pulse.Error as e:
            out.append(f"error {e.kind}")
    for sub in mine:
        acked = client.@@pu_ack(«sub, last[sub]») if sub in last else 0
        out.append(f"{sub} acked {acked}")
        client.@@pu_unsubscribe(«sub»)
        out.append(f"{sub} closed")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
