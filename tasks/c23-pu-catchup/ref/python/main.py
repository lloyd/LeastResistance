import sys

import pulse


class Tally:
    def __init__(self, floor):
        self.floor = floor
        self.handled = self.rejected = self.total = 0
        self.top = None

    def __call__(self, ev):
        if ev.value < self.floor:
            self.rejected += 1
            return False
        self.handled += 1
        self.total += ev.value
        self.top = ev.id
        return True


def main():
    lines = sys.stdin.read().splitlines()
    client = pulse.connect()
    out, attached = [], []
    for line in lines[:-1]:
        sub, floor = (int(x) for x in line.split())
        tally = Tally(floor)
        try:
            n = client.@@pu_attach(«sub, tally»)
        except pulse.NotFound:
            out.append(f"{sub} missing")
            continue
        except pulse.Conflict:
            out.append(f"{sub} busy")
            continue
        attached.append((sub, tally))
        out.append(f"{sub} attached {n}")
    until = int(lines[-1].split()[1])
    try:
        out.append(f"clock {until} emitted {client.@@pu_advance_to(«until»)}")
    except pulse.Invalid:
        out.append(f"cannot advance to {until}")
    for sub, t in attached:
        acked = client.@@pu_ack(«sub, t.top») if t.top is not None else 0
        out.append(f"{sub} handled {t.handled} rejected {t.rejected} sum {t.total} acked {acked}")
        client.@@pu_detach(«sub»)
    sys.stdout.write("".join(x + "\n" for x in out))


main()
