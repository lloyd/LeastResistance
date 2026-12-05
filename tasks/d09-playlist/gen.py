import string

ALNUM = string.ascii_lowercase + string.digits


class Playlist:
    """A doubly linked list keyed by name; "" is the sentinel at both ends."""

    def __init__(self):
        self.nxt, self.prv = {"": ""}, {"": ""}

    def link_after(self, x, y):
        z = self.nxt[y]
        self.nxt[y], self.prv[x], self.nxt[x], self.prv[z] = x, y, z, x

    def unlink(self, x):
        p, z = self.prv.pop(x), self.nxt.pop(x)
        self.nxt[p], self.prv[z] = z, p

    def run(self, cmd):
        op = cmd[0]
        if op == "add":
            self.link_after(cmd[1], self.prv[""])
        elif op == "ins":
            self.link_after(cmd[1], cmd[2])
        elif op == "del":
            self.unlink(cmd[1])
        elif op == "mv":
            if self.prv[cmd[1]] != cmd[2]:
                self.unlink(cmd[1])
                self.link_after(cmd[1], cmd[2])
        elif op == "top":
            self.unlink(cmd[1])
            self.link_after(cmd[1], "")
        else:
            x, k, seen = cmd[1], int(cmd[2]), []
            while x and len(seen) < k:
                seen.append(x)
                x = self.nxt[x]
            return " ".join(seen)
        return None

    def items(self):
        out, x = [], self.nxt[""]
        while x:
            out.append(x)
            x = self.nxt[x]
        return out


def run_list(cmds):
    """The same rules on a plain list, to cross-check small cases."""
    lst, out = [], []
    for cmd in cmds:
        op = cmd[0]
        if op == "add":
            lst.append(cmd[1])
        elif op == "ins":
            lst.insert(lst.index(cmd[2]) + 1, cmd[1])
        elif op == "del":
            lst.remove(cmd[1])
        elif op == "mv":
            lst.remove(cmd[1])
            lst.insert(lst.index(cmd[2]) + 1, cmd[1])
        elif op == "top":
            lst.remove(cmd[1])
            lst.insert(0, cmd[1])
        else:
            i = lst.index(cmd[1])
            out.append(" ".join(lst[i:i + int(cmd[2])]))
    return out, lst


def solve(inp: str) -> str:
    lines = inp.split("\n")
    q = int(lines[0])
    cmds = [line.split() for line in lines[1:1 + q]]
    pl, out = Playlist(), []
    for cmd in cmds:
        r = pl.run(cmd)
        if r is not None:
            out.append(r)
    items = pl.items()
    if q <= 3000:
        assert (out, items) == run_list(cmds)
    out.append(str(len(items)))
    out.extend(items)
    return "".join(s + "\n" for s in out)


def fmt(cmds):
    return f"{len(cmds)}\n" + "".join(c + "\n" for c in cmds)


class Names:
    """Present names in an array with positions, for O(1) random choice and removal."""

    def __init__(self, rng, width):
        self.rng, self.width, self.arr, self.pos, self.used = rng, width, [], {}, set()

    def fresh(self):
        while True:
            s = "".join(self.rng.choices(ALNUM, k=self.rng.randint(1, self.width)))
            if s not in self.pos and (s not in self.used or self.rng.random() < 0.3):
                self.used.add(s)
                self.pos[s] = len(self.arr)
                self.arr.append(s)
                return s

    def pick(self):
        return self.rng.choice(self.arr)

    def remove(self, s):
        i, last = self.pos.pop(s), self.arr.pop()
        if last != s:
            self.arr[i], self.pos[last] = last, i


def script(rng, q, build, width, weights):
    names, cmds = Names(rng, width), []
    for _ in range(min(build, q)):
        cmds.append(f"add {names.fresh()}")
    kinds = ["add", "ins", "del", "mv", "top", "show"]
    while len(cmds) < q:
        op = rng.choices(kinds, weights)[0]
        n = len(names.arr)
        if op == "add" or n == 0 or (op == "mv" and n < 2):
            cmds.append(f"add {names.fresh()}")
        elif op == "ins":
            y = names.pick()
            cmds.append(f"ins {names.fresh()} {y}")
        elif op == "del":
            x = names.pick()
            names.remove(x)
            cmds.append(f"del {x}")
        elif op == "mv":
            x, y = names.pick(), names.pick()
            while y == x:
                y = names.pick()
            cmds.append(f"mv {x} {y}")
        elif op == "top":
            cmds.append(f"top {names.pick()}")
        else:
            cmds.append(f"show {names.pick()} {rng.randint(1, 20)}")
    return cmds


def public():
    return [
        fmt(["add a", "add b", "add c", "ins x a", "show a 3", "mv a c", "show b 9", "del x"]),
        fmt(["add song1", "add song2", "top song2", "ins song3 song2", "mv song1 song2", "show song2 2", "del song2", "add song2"]),
        fmt(["add z", "del z", "add z", "add y", "mv y z", "mv z y", "top z", "show y 1"]),
        fmt(["add p", "add q", "add r", "del p", "del r", "del q"]),
        fmt(["add a1", "ins b2 a1", "ins c3 a1", "show a1 20", "top c3", "show a1 20", "mv a1 b2", "show c3 4"]),
    ]


def hidden(rng):
    cases = []
    for _ in range(12):
        cases.append(fmt(script(rng, rng.randint(1, 40), rng.randint(0, 10), rng.choice([1, 2, 6]), [3, 3, 2, 3, 1, 3])))
    for _ in range(8):
        q = rng.randint(1000, 20000)
        cases.append(fmt(script(rng, q, q // 3, 6, [2, 3, 2, 3, 1, 3])))
    for _ in range(10):
        cases.append(fmt(script(rng, 250000, 100000, 6, [1, 4, 1, 4, 1, 3])))
    rng.shuffle(cases)
    return cases
