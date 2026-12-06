"""A small text adventure: reads a world, then plays the commands that follow."""

import copy
import re
import sys
from collections import deque
from dataclasses import dataclass, field
from typing import Callable, Union

DIRECTIONS = ("north", "south", "east", "west", "up", "down")
DEFAULT_CAPACITY = 10
UNDO_DEPTH = 10
SLOT_RE = re.compile(r"[a-z0-9]{1,12}")


class CommandError(Exception):
    """A command that cannot be carried out; it changes nothing."""


@dataclass(eq=False)
class Room:
    id: str
    title: str
    dark: bool = False
    points: int = 0
    visited: bool = False
    exits: dict[str, str] = field(default_factory=dict)
    # Each locked exit maps to the id of the item that unlocks it.
    locked: dict[str, str] = field(default_factory=dict)
    items: list["Item"] = field(default_factory=list)


@dataclass(eq=False)
class Player:
    """The player is a place too: its items are the inventory."""

    room: Room
    capacity: int = DEFAULT_CAPACITY
    score: int = 0
    moves: int = 0
    items: list["Item"] = field(default_factory=list)


Place = Union[Room, "Item", Player]


@dataclass(eq=False)
class Item:
    """An item's place always lists the item among its items, and only that place does."""

    id: str
    place: Place
    weight: int = 1
    points: int = 0
    container: bool = False
    is_open: bool = True
    fixed: bool = False
    light: bool = False
    lit: bool = False
    fuel: int | None = None
    taken: bool = False
    items: list["Item"] = field(default_factory=list)

    def total_weight(self) -> int:
        return self.weight + sum(inner.total_weight() for inner in self.items)

    def outer_place(self) -> tuple[list["Item"], Room | Player]:
        """The containers around this item, innermost first, and the room or player beyond them."""
        around: list[Item] = []
        place = self.place
        while isinstance(place, Item):
            around.append(place)
            place = place.place
        return around, place

    def show(self) -> str:
        text = self.id + ("(lit)" if self.lit else "")
        if self.container and self.is_open:
            text += "[" + ", ".join(inner.show() for inner in sorted_items(self.items)) + "]"
        return text


def sorted_items(items: list[Item]) -> list[Item]:
    return sorted(items, key=lambda item: item.id)


def move_item(item: Item, place: Place) -> None:
    item.place.items.remove(item)
    place.items.append(item)
    item.place = place


@dataclass
class State:
    """Everything a command can change. Rooms, items and the player point at each other,
    so they are always copied together: one deepcopy keeps those links inside the copy."""

    rooms: dict[str, Room]
    items: dict[str, Item]
    player: Player


class World:
    """Builds the rooms, items and player from the world section."""

    def __init__(self, lines: list[str]) -> None:
        self.rooms: dict[str, Room] = {}
        self.items: dict[str, Item] = {}
        self.start: str | None = None
        self.capacity = DEFAULT_CAPACITY
        for line in lines:
            words = line.split()
            if words:
                self.define(words)

    def define(self, words: list[str]) -> None:
        kind, args = words[0], words[1:]
        if kind == "room":
            self.rooms[args[0]] = Room(args[0], " ".join(args[1:]))
        elif kind == "dark":
            self.rooms[args[0]].dark = True
        elif kind == "points":
            self.rooms[args[0]].points = int(args[1])
        elif kind == "exit":
            self.rooms[args[0]].exits[args[1]] = args[2]
        elif kind == "door":
            self.rooms[args[0]].locked[args[1]] = args[2]
        elif kind == "item":
            self.define_item(args[0], args[1], args[2:])
        elif kind == "start":
            self.start = args[0]
        elif kind == "capacity":
            self.capacity = int(args[0])

    def define_item(self, item_id: str, where: str, flags: list[str]) -> None:
        place: Place = self.items[where] if where in self.items else self.rooms[where]
        item = Item(item_id, place)
        for flag in flags:
            name, _, value = flag.partition("=")
            if name == "weight":
                item.weight = int(value)
            elif name == "points":
                item.points = int(value)
            elif name == "fuel":
                item.fuel = int(value)
            elif name == "container":
                item.container = True
            elif name == "closed":
                item.is_open = False
            elif name == "fixed":
                item.fixed = True
            elif name == "light":
                item.light = True
        place.items.append(item)
        self.items[item_id] = item

    def player(self) -> Player:
        assert self.start is not None
        room = self.rooms[self.start]
        room.visited = True
        return Player(room, self.capacity)


class Game:
    def __init__(self, world: World) -> None:
        self.rooms = world.rooms
        self.items = world.items
        self.player = world.player()
        self.out: list[str] = []
        self.slots: dict[str, State] = {}
        self.history: deque[State] = deque(maxlen=UNDO_DEPTH)
        # Each handler gets the command's arguments and returns whether a turn passes.
        self.commands: dict[str, tuple[int, Callable[[list[str]], bool]]] = {
            "look": (0, self.look),
            "go": (1, self.go),
            "take": (1, self.take),
            "drop": (1, self.drop),
            "put": (3, self.put),
            "examine": (1, self.examine),
            "open": (1, self.open),
            "close": (1, self.close),
            "unlock": (1, self.unlock),
            "light": (1, self.light),
            "extinguish": (1, self.extinguish),
            "wait": (0, self.wait),
            "inventory": (0, self.inventory),
            "score": (0, self.score),
            "save": (1, self.save),
            "restore": (1, self.restore),
            "undo": (0, self.undo),
            "saves": (0, self.list_saves),
        }

    def capture(self) -> State:
        return copy.deepcopy(State(self.rooms, self.items, self.player))

    def load(self, state: State) -> None:
        # Copy again: the stored state must survive whatever the game does next.
        state = copy.deepcopy(state)
        self.rooms, self.items, self.player = state.rooms, state.items, state.player

    # Queries.

    def carried(self, item: Item) -> bool:
        return item.outer_place()[1] is self.player

    def present(self, item: Item) -> bool:
        """All containers around the item are open and it is with the player or in the player's room."""
        around, outer = item.outer_place()
        return all(c.is_open for c in around) and (outer is self.player or outer is self.player.room)

    def room_lit(self) -> bool:
        if not self.player.room.dark:
            return True
        return any(item.lit and self.present(item) for item in self.items.values())

    def reachable(self, item_id: str) -> Item:
        item = self.items.get(item_id)
        if item is None or not self.present(item):
            raise CommandError("no such item")
        if item.outer_place()[1] is not self.player and not self.room_lit():
            raise CommandError("no such item")
        return item

    def carried_weight(self) -> int:
        return sum(item.total_weight() for item in self.player.items)

    def in_inventory(self, item_id: str) -> Item:
        item = self.items.get(item_id)
        if item is None or item.place is not self.player:
            raise CommandError("not carried")
        return item

    def container(self, item_id: str) -> Item:
        item = self.reachable(item_id)
        if not item.container:
            raise CommandError("not a container")
        return item

    def lamp(self, item_id: str) -> Item:
        item = self.reachable(item_id)
        if not item.light:
            raise CommandError("not a light")
        return item

    # Commands.

    def look(self, args: list[str]) -> bool:
        if not self.room_lit():
            self.out.append("it is dark")
            return False
        room = self.player.room
        exits = [d + ("*" if d in room.locked else "") for d in DIRECTIONS if d in room.exits]
        items = [item.show() for item in sorted_items(room.items)]
        self.out.append(room.title)
        self.out.append("exits: " + (" ".join(exits) if exits else "none"))
        self.out.append("items: " + (", ".join(items) if items else "none"))
        return False

    def go(self, args: list[str]) -> bool:
        room, direction = self.player.room, args[0]
        if direction not in room.exits:
            raise CommandError("no exit")
        if direction in room.locked:
            raise CommandError("locked")
        self.player.room = self.rooms[room.exits[direction]]
        if not self.player.room.visited:
            self.player.room.visited = True
            self.player.score += self.player.room.points
        self.look([])
        return True

    def take(self, args: list[str]) -> bool:
        item = self.reachable(args[0])
        if item.place is self.player:
            raise CommandError("already carried")
        if item.fixed:
            raise CommandError("fixed")
        if not self.carried(item) and self.carried_weight() + item.total_weight() > self.player.capacity:
            raise CommandError("too heavy")
        move_item(item, self.player)
        if not item.taken:
            item.taken = True
            self.player.score += item.points
        self.out.append(f"taken {item.id}")
        return True

    def drop(self, args: list[str]) -> bool:
        if args[0] == "all":
            items = sorted_items(self.player.items)
            if not items:
                raise CommandError("not carried")
        else:
            items = [self.in_inventory(args[0])]
        for item in items:
            move_item(item, self.player.room)
            self.out.append(f"dropped {item.id}")
        return True

    def examine(self, args: list[str]) -> bool:
        item = self.reachable(args[0])
        parts = [item.id, f"weight={item.total_weight()}"]
        if item.container:
            parts.append("open" if item.is_open else "closed")
        if item.light:
            parts.append("lit" if item.lit else "unlit")
        if item.fuel is not None:
            parts.append(f"fuel={item.fuel}")
        if item.fixed:
            parts.append("fixed")
        self.out.append(" ".join(parts))
        return False

    def put(self, args: list[str]) -> bool:
        if args[1] != "in":
            raise CommandError("unknown command")
        item = self.in_inventory(args[0])
        target = self.container(args[2])
        if not target.is_open:
            raise CommandError("closed")
        if target is item or item in target.outer_place()[0]:
            raise CommandError("impossible")
        move_item(item, target)
        self.out.append("done")
        return True

    def open(self, args: list[str]) -> bool:
        item = self.container(args[0])
        if item.is_open:
            raise CommandError("already open")
        item.is_open = True
        self.out.append(f"opened {item.id}")
        return True

    def close(self, args: list[str]) -> bool:
        item = self.container(args[0])
        if not item.is_open:
            raise CommandError("already closed")
        item.is_open = False
        self.out.append(f"closed {item.id}")
        return True

    def unlock(self, args: list[str]) -> bool:
        room, direction = self.player.room, args[0]
        if direction not in room.exits:
            raise CommandError("no exit")
        if direction not in room.locked:
            raise CommandError("not locked")
        if not self.carried(self.items[room.locked[direction]]):
            raise CommandError("no key")
        del room.locked[direction]
        self.out.append(f"unlocked {direction}")
        return True

    def light(self, args: list[str]) -> bool:
        item = self.lamp(args[0])
        if item.lit:
            raise CommandError("already lit")
        if item.fuel == 0:
            raise CommandError("no fuel")
        item.lit = True
        self.out.append(f"lit {item.id}")
        return True

    def extinguish(self, args: list[str]) -> bool:
        item = self.lamp(args[0])
        if not item.lit:
            raise CommandError("not lit")
        item.lit = False
        self.out.append(f"extinguished {item.id}")
        return True

    def wait(self, args: list[str]) -> bool:
        self.out.append("time passes")
        return True

    def inventory(self, args: list[str]) -> bool:
        items = [item.show() for item in sorted_items(self.player.items)]
        listing = ", ".join(items) if items else "nothing"
        self.out.append(f"carrying: {listing} weight={self.carried_weight()}/{self.player.capacity}")
        return False

    def score(self, args: list[str]) -> bool:
        self.out.append(f"score {self.player.score} moves {self.player.moves}")
        return False

    @staticmethod
    def slot(name: str) -> str:
        if not SLOT_RE.fullmatch(name):
            raise CommandError("unknown command")
        return name

    def save(self, args: list[str]) -> bool:
        name = self.slot(args[0])
        self.slots[name] = self.capture()
        self.out.append(f"saved {name}")
        return False

    def restore(self, args: list[str]) -> bool:
        name = self.slot(args[0])
        if name not in self.slots:
            raise CommandError("no such save")
        self.history.append(self.capture())
        self.load(self.slots[name])
        self.out.append(f"restored {name}")
        self.look([])
        return False

    def undo(self, args: list[str]) -> bool:
        if not self.history:
            raise CommandError("nothing to undo")
        # A popped record is never used again, so it needs no copy.
        state = self.history.pop()
        self.rooms, self.items, self.player = state.rooms, state.items, state.player
        self.out.append("undone")
        self.look([])
        return False

    def list_saves(self, args: list[str]) -> bool:
        listing = ", ".join(f"{name}({self.slots[name].player.moves})" for name in sorted(self.slots))
        self.out.append("saves: " + (listing or "none"))
        return False

    # The game loop.

    def pass_turn(self) -> None:
        self.player.moves += 1
        for item in sorted_items(list(self.items.values())):
            if item.lit and item.fuel is not None:
                item.fuel -= 1
                if item.fuel == 0:
                    item.lit = False
                    self.out.append(f"{item.id} goes out")

    def play(self, line: str) -> None:
        words = line.split()
        if not words:
            return
        if len(words) == 1 and words[0] in DIRECTIONS:
            words = ["go", words[0]]
        try:
            arity, handler = self.commands.get(words[0], (-1, None))
            if handler is None or len(words) - 1 != arity:
                raise CommandError("unknown command")
            before = self.capture() if words[0] not in ("save", "restore", "undo", "saves") else None
            if handler(words[1:]):
                assert before is not None
                self.history.append(before)
                self.pass_turn()
        except CommandError as err:
            self.out.append(f"error: {err}")

    def finish(self) -> list[str]:
        self.out.append(f"final score {self.player.score} moves {self.player.moves}")
        return self.out


def main() -> None:
    lines = sys.stdin.read().split("\n")
    # A final newline ends the last line rather than starting another.
    if lines and lines[-1] == "":
        lines.pop()
    split = lines.index("%%")
    game = Game(World(lines[:split]))
    for line in lines[split + 1 :]:
        game.play(line)
    sys.stdout.write("".join(line + "\n" for line in game.finish()))


if __name__ == "__main__":
    main()
