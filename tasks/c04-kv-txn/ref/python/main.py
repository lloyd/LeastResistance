import sys

import kvtape


class Failed(Exception):
    def __init__(self, kind):
        super().__init__(kind)
        self.kind = kind


class Group:
    def __init__(self, client):
        self.client = client
        self.marks = {}
        self.written = 0

    def mark(self, *tapes):
        for t in tapes:
            if t not in self.marks:
                self.marks[t] = self.client.@@mark(«t»)

    def apply(self, f):
        c = self.client
        op = f[0]
        if op == "set":
            self.mark(f[1])
            c.@@put(«f[1], f[2], int(f[3])»)
            self.written += 1
        elif op == "del":
            self.mark(f[1])
            c.@@remove(«f[1], f[2]»)
            self.written += 1
        elif op == "add":
            self.mark(f[1])
            value = c.@@get(«f[1], f[2]») + int(f[3])
            c.@@put(«f[1], f[2], value»)
            self.written += 1
        elif op == "move":
            src, dst, key = f[1:4]
            self.mark(src, dst)
            value = c.@@get(«src, key»)
            c.@@put(«dst, key, value»)
            self.written += 1
            c.@@remove(«src, key»)
            self.written += 1
        elif op == "expect":
            if c.@@get(«f[1], f[2]») != int(f[3]):
                raise Failed("mismatch")
        elif op == "abort":
            raise Failed("aborted")

    def run(self, ops):
        for n, f in enumerate(ops, 1):
            try:
                self.apply(f)
            except (Failed, kvtape.Error) as e:
                for t, m in self.marks.items():
                    self.client.@@rewind(«t, m»)
                return f"failed {n} {e.kind} undone {self.written}"
        return f"ok {self.written}"


def top(client, f):
    cmd, tape = f[0], f[1]
    try:
        if cmd == "check":
            records = client.@@records(«tape»)
            return f"{tape} records {records} live {client.@@size(«tape»)}"
        return f"{tape} dropped {client.@@compact(«tape»)}"
    except kvtape.NotFound:
        return f"{tape} missing"
    except kvtape.Invalid:
        return f"{tape} invalid"


def main():
    client = kvtape.connect()
    out, label, ops = [], None, []
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if not f:
            continue
        if label is not None:
            if f[0] == "end":
                out.append(f"{label} {Group(client).run(ops)}")
                label = None
            else:
                ops.append(f)
        elif f[0] == "begin":
            label, ops = f[1], []
        else:
            out.append(top(client, f))
    sys.stdout.write("".join(x + "\n" for x in out))


main()
