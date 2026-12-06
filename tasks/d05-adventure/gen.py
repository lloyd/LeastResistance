import copy
import re

DIRS = ["north", "south", "east", "west", "up", "down"]
SLOT = re.compile(r"[a-z0-9]{1,12}\Z")
UNDO_DEPTH = 10


class World:
    def __init__(self):
        self.titles, self.dark, self.points, self.exits = {}, set(), {}, {}
        self.locks = {}  # (room, dir) -> key item
        self.flags, self.weight, self.ipoints, self.fuel0 = {}, {}, {}, {}
        self.start_loc = {}
        self.start, self.capacity = None, 10


class State:
    def __init__(self, w):
        self.room = w.start
        self.loc = dict(w.start_loc)  # item -> ("room", r) | ("item", i) | ("inv", "")
        self.open = {i for i in w.flags if "container" in w.flags[i] and "closed" not in w.flags[i]}
        self.lit = set()
        self.fuel = dict(w.fuel0)
        self.locked = set(w.locks)
        self.visited = {w.start}
        self.scored = set()
        self.score = 0
        self.moves = 0


def parse_world(lines):
    w = World()
    for line in lines:
        f = line.split()
        if not f:
            continue
        k = f[0]
        if k == "room":
            w.titles[f[1]] = " ".join(f[2:])
            w.exits[f[1]] = {}
        elif k == "dark":
            w.dark.add(f[1])
        elif k == "points":
            w.points[f[1]] = int(f[2])
        elif k == "exit":
            w.exits[f[1]][f[2]] = f[3]
        elif k == "door":
            w.locks[(f[1], f[2])] = f[3]
        elif k == "item":
            name, where = f[1], f[2]
            w.start_loc[name] = ("item", where) if where in w.flags else ("room", where)
            fl = set()
            w.weight[name] = 1
            w.ipoints[name] = 0
            for x in f[3:]:
                if x.startswith("weight="):
                    w.weight[name] = int(x[7:])
                elif x.startswith("points="):
                    w.ipoints[name] = int(x[7:])
                elif x.startswith("fuel="):
                    w.fuel0[name] = int(x[5:])
                else:
                    fl.add(x)
            w.flags[name] = fl
        elif k == "start":
            w.start = f[1]
        elif k == "capacity":
            w.capacity = int(f[1])
    return w


class Err(Exception):
    pass


class Game:
    def __init__(self, world_lines):
        self.w = parse_world(world_lines)
        self.s = State(self.w)
        self.slots, self.undo = {}, []
        self.out = []

    def contents(self, where):
        return sorted(i for i, l in self.s.loc.items() if l == where)

    def chain(self, i):
        """The containers around i, innermost first, and where the outermost lies."""
        path = []
        l = self.s.loc[i]
        while l[0] == "item":
            path.append(l[1])
            l = self.s.loc[l[1]]
        return path, l

    def carried(self, i):
        return self.chain(i)[1][0] == "inv"

    def lit_room(self):
        s = self.s
        if s.room not in self.w.dark:
            return True
        for i in s.lit:
            path, base = self.chain(i)
            if all(c in s.open for c in path) and (base[0] == "inv" or base == ("room", s.room)):
                return True
        return False

    def reachable(self, i):
        s = self.s
        if i not in s.loc:
            return False
        path, base = self.chain(i)
        if not all(c in s.open for c in path):
            return False
        return base[0] == "inv" or (base == ("room", s.room) and self.lit_room())

    def weight(self, i):
        return self.w.weight[i] + sum(self.weight(c) for c in self.contents(("item", i)))

    def render(self, i):
        t = i + ("(lit)" if i in self.s.lit else "")
        if "container" in self.w.flags[i] and i in self.s.open:
            t += "[" + ", ".join(self.render(c) for c in self.contents(("item", i))) + "]"
        return t

    def look(self):
        s, w, out = self.s, self.w, self.out
        if not self.lit_room():
            out.append("it is dark")
            return
        out.append(w.titles[s.room])
        ex = [d + ("*" if (s.room, d) in s.locked else "") for d in DIRS if d in w.exits[s.room]]
        out.append("exits: " + (" ".join(ex) if ex else "none"))
        its = self.contents(("room", s.room))
        out.append("items: " + (", ".join(self.render(i) for i in its) if its else "none"))

    def tick(self):
        s = self.s
        s.moves += 1
        for i in sorted(s.lit):
            if i in s.fuel:
                s.fuel[i] -= 1
                if s.fuel[i] == 0:
                    s.lit.discard(i)
                    self.out.append(f"{i} goes out")

    def step(self, cmd):
        f = cmd.split()
        if not f:
            return
        before = copy.deepcopy(self.s)
        try:
            turn = self.act(f)
            if turn:
                self.undo.append(before)
                self.tick()
            elif f[0] == "restore":
                self.undo.append(before)
            del self.undo[:-UNDO_DEPTH]
        except Err as e:
            self.out.append(f"error: {e}")

    def act(self, f):
        """Carries out a command; returns whether a turn passes."""
        s, w, out = self.s, self.w, self.out
        op = f[0]
        if op in DIRS and len(f) == 1:
            f = ["go", op]
            op = "go"
        n = len(f)
        if op == "look" and n == 1:
            self.look()
            return False
        if op == "go" and n == 2:
            d = f[1]
            if d not in w.exits[s.room]:
                raise Err("no exit")
            if (s.room, d) in s.locked:
                raise Err("locked")
            s.room = w.exits[s.room][d]
            if s.room not in s.visited:
                s.visited.add(s.room)
                s.score += w.points.get(s.room, 0)
            self.look()
            return True
        if op == "take" and n == 2:
            i = f[1]
            if not self.reachable(i):
                raise Err("no such item")
            if s.loc[i] == ("inv", ""):
                raise Err("already carried")
            if "fixed" in w.flags[i]:
                raise Err("fixed")
            if not self.carried(i):
                held = sum(self.weight(c) for c in self.contents(("inv", "")))
                if held + self.weight(i) > w.capacity:
                    raise Err("too heavy")
            s.loc[i] = ("inv", "")
            if i not in s.scored:
                s.scored.add(i)
                s.score += w.ipoints[i]
            out.append(f"taken {i}")
            return True
        if op == "drop" and n == 2 and f[1] == "all":
            its = self.contents(("inv", ""))
            if not its:
                raise Err("not carried")
            for i in its:
                s.loc[i] = ("room", s.room)
                out.append(f"dropped {i}")
            return True
        if op == "examine" and n == 2:
            i = f[1]
            if not self.reachable(i):
                raise Err("no such item")
            t = f"{i} weight={self.weight(i)}"
            if "container" in w.flags[i]:
                t += " open" if i in s.open else " closed"
            if "light" in w.flags[i]:
                t += " lit" if i in s.lit else " unlit"
            if i in s.fuel:
                t += f" fuel={s.fuel[i]}"
            if "fixed" in w.flags[i]:
                t += " fixed"
            out.append(t)
            return False
        if op == "drop" and n == 2:
            i = f[1]
            if s.loc.get(i) != ("inv", ""):
                raise Err("not carried")
            s.loc[i] = ("room", s.room)
            out.append(f"dropped {i}")
            return True
        if op == "put" and n == 4 and f[2] == "in":
            i, c = f[1], f[3]
            if s.loc.get(i) != ("inv", ""):
                raise Err("not carried")
            if not self.reachable(c):
                raise Err("no such item")
            if "container" not in w.flags[c]:
                raise Err("not a container")
            if c not in s.open:
                raise Err("closed")
            if c == i or i in self.chain(c)[0]:
                raise Err("impossible")
            s.loc[i] = ("item", c)
            out.append("done")
            return True
        if op in ("open", "close") and n == 2:
            c = f[1]
            if not self.reachable(c):
                raise Err("no such item")
            if "container" not in w.flags[c]:
                raise Err("not a container")
            if (c in s.open) == (op == "open"):
                raise Err("already open" if op == "open" else "already closed")
            if op == "open":
                s.open.add(c)
                out.append(f"opened {c}")
            else:
                s.open.discard(c)
                out.append(f"closed {c}")
            return True
        if op == "unlock" and n == 2:
            d = f[1]
            if d not in w.exits[s.room]:
                raise Err("no exit")
            if (s.room, d) not in s.locked:
                raise Err("not locked")
            if not self.carried(w.locks[(s.room, d)]):
                raise Err("no key")
            s.locked.discard((s.room, d))
            out.append(f"unlocked {d}")
            return True
        if op in ("light", "extinguish") and n == 2:
            i = f[1]
            if not self.reachable(i):
                raise Err("no such item")
            if "light" not in w.flags[i]:
                raise Err("not a light")
            if op == "light":
                if i in s.lit:
                    raise Err("already lit")
                if s.fuel.get(i, 1) == 0:
                    raise Err("no fuel")
                s.lit.add(i)
                out.append(f"lit {i}")
            else:
                if i not in s.lit:
                    raise Err("not lit")
                s.lit.discard(i)
                out.append(f"extinguished {i}")
            return True
        if op == "wait" and n == 1:
            out.append("time passes")
            return True
        if op == "inventory" and n == 1:
            its = self.contents(("inv", ""))
            held = sum(self.weight(c) for c in its)
            listing = ", ".join(self.render(i) for i in its) if its else "nothing"
            out.append(f"carrying: {listing} weight={held}/{w.capacity}")
            return False
        if op == "score" and n == 1:
            out.append(f"score {s.score} moves {s.moves}")
            return False
        if op == "save" and n == 2 and SLOT.match(f[1]):
            self.slots[f[1]] = copy.deepcopy(s)
            out.append(f"saved {f[1]}")
            return False
        if op == "restore" and n == 2 and SLOT.match(f[1]):
            if f[1] not in self.slots:
                raise Err("no such save")
            self.s = copy.deepcopy(self.slots[f[1]])
            out.append(f"restored {f[1]}")
            self.look()
            return False
        if op == "undo" and n == 1:
            if not self.undo:
                raise Err("nothing to undo")
            self.s = self.undo.pop()
            out.append("undone")
            self.look()
            return False
        if op == "saves" and n == 1:
            names = sorted(self.slots)
            listing = ", ".join(f"{k}({self.slots[k].moves})" for k in names) if names else "none"
            out.append("saves: " + listing)
            return False
        raise Err("unknown command")


def solve(inp: str) -> str:
    lines = inp.split("\n")[:-1]
    cut = lines.index("%%")
    g = Game(lines[:cut])
    for cmd in lines[cut + 1:]:
        g.step(cmd)
    g.out.append(f"final score {g.s.score} moves {g.s.moves}")
    return "".join(x + "\n" for x in g.out)


ROOM_NAMES = ["hall", "cellar", "attic", "garden", "vault", "kitchen", "study", "tower", "crypt", "porch"]
TITLES = {"hall": "Great Hall", "cellar": "Damp Cellar", "attic": "Dusty Attic", "garden": "Overgrown Garden",
          "vault": "Old Vault", "kitchen": "Cold Kitchen", "study": "Quiet Study", "tower": "Windy Tower",
          "crypt": "Silent Crypt", "porch": "Front Porch"}
OPP = {"north": "south", "south": "north", "east": "west", "west": "east", "up": "down", "down": "up"}
ITEM_NAMES = ["coin", "gem", "rope", "book", "bread", "map", "ring", "sword", "statue", "skull", "scroll", "bell"]


def rand_world(rng):
    rooms = rng.sample(ROOM_NAMES, rng.randint(3, 7))
    lines = [f"room {r} {TITLES[r]}" for r in rooms]
    exits = {r: {} for r in rooms}
    for k in range(1, len(rooms)):
        a = rooms[k]
        for _ in range(10):
            b = rng.choice(rooms[:k])
            free = [d for d in DIRS if d not in exits[a] and OPP[d] not in exits[b]]
            if free:
                d = rng.choice(free)
                exits[a][d] = b
                exits[b][OPP[d]] = a
                break
    for _ in range(rng.randint(0, 2)):
        a, b = rng.sample(rooms, 2)
        free = [d for d in DIRS if d not in exits[a]]
        if free:
            exits[a][rng.choice(free)] = b
    for r in rooms:
        for d, t in exits[r].items():
            lines.append(f"exit {r} {d} {t}")
    for r in rooms[1:]:
        if rng.random() < 0.25:
            lines.append(f"dark {r}")
        if rng.random() < 0.4:
            lines.append(f"points {r} {rng.randint(1, 20)}")
    items = []
    containers = []
    lamp_names = rng.sample(["lamp", "torch", "candle"], rng.randint(1, 3))
    for name in rng.sample(["box", "chest", "sack", "jar"], rng.randint(1, 3)):
        where = rng.choice(rooms + containers) if containers and rng.random() < 0.3 else rng.choice(rooms)
        flags = ["container"]
        if rng.random() < 0.5:
            flags.append("closed")
        if rng.random() < 0.3:
            flags.append("fixed")
        flags.append(f"weight={rng.randint(1, 5)}")
        lines.append(f"item {name} {where} " + " ".join(flags))
        containers.append(name)
        items.append(name)
    for name in lamp_names:
        where = rng.choice(rooms + containers)
        flags = ["light"]
        if rng.random() < 0.7:
            flags.append(f"fuel={rng.randint(1, 30)}")
        lines.append(f"item {name} {where} " + " ".join(flags))
        items.append(name)
    keys = []
    for (r, d) in rng.sample([(r, d) for r in rooms for d in exits[r]], min(2, sum(len(e) for e in exits.values()))):
        if rng.random() < 0.6:
            key = f"key{len(keys) + 1}"
            keys.append(key)
            lines.append(f"door {r} {d} {key}")
            lines.append(f"item {key} {rng.choice(rooms + containers)}")
            items.append(key)
    for name in rng.sample(ITEM_NAMES, rng.randint(3, 7)):
        where = rng.choice(rooms + containers)
        flags = []
        if rng.random() < 0.5:
            flags.append(f"weight={rng.randint(0, 8)}")
        if rng.random() < 0.4:
            flags.append(f"points={rng.randint(1, 10)}")
        if rng.random() < 0.1:
            flags.append("fixed")
        lines.append(f"item {name} {where} " + " ".join(flags))
        items.append(name)
    lines.append(f"start {rooms[0]}")
    if rng.random() < 0.6:
        lines.append(f"capacity {rng.randint(4, 15)}")
    return lines, rooms, items, containers


def rand_commands(rng, world, n, new):
    """Plays a game that mostly makes sense, so that most commands succeed."""
    g = Game(world)
    w = g.w
    items = sorted(w.flags)
    containers = [i for i in items if "container" in w.flags[i]]
    lights = [i for i in items if "light" in w.flags[i]]
    slots = ["a", "b", "slot1", "x9"]
    cmds = []
    while len(cmds) < n:
        s = g.s
        reach = [i for i in items if g.reachable(i)]
        inv = g.contents(("inv", ""))
        r = rng.random()
        if r < 0.22:
            exits = sorted(w.exits[s.room])
            d = rng.choice(exits) if exits and rng.random() < 0.9 else rng.choice(DIRS)
            if (s.room, d) in s.locked and rng.random() < 0.7:
                cmd = f"unlock {d}"
            else:
                cmd = d if rng.random() < 0.6 else f"go {d}"
        elif r < 0.38:
            pool = [i for i in reach if i not in inv]
            keys = [i for i in pool if i.startswith("key")]
            if keys and rng.random() < 0.6:
                pool = keys
            if not pool and rng.random() < 0.8:
                continue
            cmd = f"take {rng.choice(pool or items)}"
        elif r < 0.44:
            if not inv and rng.random() < 0.8:
                continue
            cmd = f"drop {rng.choice(inv or items)}"
        elif r < 0.50:
            pool = [c for c in containers if g.reachable(c)]
            if (not pool or not inv) and rng.random() < 0.8:
                continue
            cmd = f"put {rng.choice(inv or items)} in {rng.choice(pool or items)}"
        elif r < 0.58:
            pool = [c for c in containers if g.reachable(c)]
            if not pool and rng.random() < 0.8:
                continue
            c = rng.choice(pool or containers or items)
            cmd = f"{'close' if c in s.open and rng.random() < 0.7 else 'open'} {c}"
        elif r < 0.65:
            pool = [i for i in lights if g.reachable(i)]
            if not pool and rng.random() < 0.8:
                continue
            i = rng.choice(pool or lights)
            cmd = f"{'extinguish' if i in s.lit and rng.random() < 0.5 else 'light'} {i}"
        elif r < 0.72:
            cmd = rng.choice(["look", "inventory", "score", "wait", "look", "drop all",
                              f"examine {rng.choice(reach or items)}", f"examine {rng.choice(reach or items)}"])
        elif r < 0.74:
            cmd = rng.choice(["dance", "take", "go", "put coin on box", "look around", "", "fly north",
                              "light", "unlock", "take nothing", "drop  " + rng.choice(items)])
        elif new and r < 0.81:
            cmd = f"save {rng.choice(slots)}" if rng.random() < 0.95 else rng.choice(["save Bad", "save", "save a b"])
        elif new and r < 0.87:
            cmd = f"restore {rng.choice(slots)}"
        elif new and r < 0.97:
            cmd = "undo"
            for _ in range(rng.choice([0, 0, 0, 0, 0, 1, 2, 4, 11])):
                g.step(cmd)
                cmds.append(cmd)
        elif new:
            cmd = rng.choice(["saves", "undo now", "restore", "saves all"])
        else:
            cmd = rng.choice(["look", "wait"])
        g.step(cmd)
        cmds.append(cmd)
    return cmds


def rand_case(rng, n, new):
    lines, rooms, items, containers = rand_world(rng)
    cmds = rand_commands(rng, lines, n, new)
    return "".join(x + "\n" for x in lines + ["%%"] + cmds)


EX1 = """room hall Great Hall
room cellar Damp Cellar
room vault Old Vault
exit hall down cellar
exit cellar up hall
exit cellar east vault
exit vault west cellar
dark cellar
points vault 10
door cellar east key
item box hall container closed weight=3
item lamp box light fuel=3
item key cellar
item gem vault weight=2 points=5
start hall
capacity 6
%%
look
open box
take lamp
down
take key
light lamp
look
take key
unlock east
east
take gem
inventory
score
"""

EX2 = """room hall Great Hall
room attic Dusty Attic
exit hall up attic
exit attic down hall
item sack hall container weight=1
item coin attic points=3
item bell hall
start hall
%%
take sack
save a
up
take coin
put coin in sack
inventory
restore a
inventory
up
take coin
restore a
up
look
saves
restore b
"""

EX3 = """room hall Great Hall
room porch Front Porch
exit hall south porch
exit porch north hall
item candle hall light fuel=2
start hall
%%
take candle
light candle
south
north
undo
undo
inventory
wait
undo
undo
undo
undo
score
"""

FIXED = [
    # A restored save must not share anything with the game that goes on.
    """room hall Great Hall
room study Quiet Study
exit hall east study
exit study west hall
item chest hall container
item jar chest container
item ring jar points=4
item torch study light fuel=5
start hall
%%
save s
take ring
close jar
close chest
east
take torch
light torch
restore s
look
take ring
inventory
restore s
look
inventory
undo
undo
undo
look
saves
""",
    # Only ten steps can be undone.
    "room hall Great Hall\nitem coin hall\nstart hall\n%%\n" + "take coin\ndrop coin\n" * 8 + "undo\n" * 12 + "score\n",
]


def public():
    import random
    return [EX1, EX2, EX3, FIXED[0], rand_case(random.Random(7), 40, True)]


def hidden(rng):
    cases = [FIXED[1]]
    for i in range(14):
        cases.append(rand_case(rng, rng.randint(20, 120), False))
    for i in range(30):
        cases.append(rand_case(rng, rng.randint(20, 160), True))
    cases.append(rand_case(rng, 3000, False))
    cases.append(rand_case(rng, 3000, True))
    return cases
