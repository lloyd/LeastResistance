"use strict";

const fs = require("fs");

const DIRECTIONS = ["north", "south", "east", "west", "up", "down"];
const DEFAULT_CAPACITY = 10;

/** A command that cannot be carried out; it changes nothing. */
class Failure extends Error {}

/** Byte order for the ASCII ids used here. */
function byId(a, b) {
  if (a.id < b.id) return -1;
  return a.id > b.id ? 1 : 0;
}

function sortedItems(items) {
  return [...items].sort(byId);
}

/** Rooms, containers and the player are places: each lists the items it holds. */
class Room {
  constructor(id, title) {
    this.id = id;
    this.title = title;
    this.dark = false;
    this.points = 0;
    this.visited = false;
    this.exits = new Map();
    // Each locked exit maps to the id of the item that unlocks it.
    this.locked = new Map();
    this.items = [];
  }
}

class Player {
  constructor(room, capacity) {
    this.room = room;
    this.capacity = capacity;
    this.score = 0;
    this.moves = 0;
    this.items = [];
  }
}

class Item {
  constructor(id, place) {
    this.id = id;
    this.place = place;
    this.weight = 1;
    this.points = 0;
    this.container = false;
    this.open = true;
    this.fixed = false;
    this.light = false;
    this.lit = false;
    this.fuel = null;
    this.taken = false;
    this.items = [];
  }

  totalWeight() {
    return this.items.reduce((sum, inner) => sum + inner.totalWeight(), this.weight);
  }

  /** The containers around this item, innermost first, and the room or player beyond them. */
  outer() {
    const around = [];
    let place = this.place;
    while (place instanceof Item) {
      around.push(place);
      place = place.place;
    }
    return { around, place };
  }

  show() {
    let text = this.id + (this.lit ? "(lit)" : "");
    if (this.container && this.open) text += `[${showAll(this.items)}]`;
    return text;
  }
}

function showAll(items) {
  return sortedItems(items)
    .map((item) => item.show())
    .join(", ");
}

function moveItem(item, place) {
  const from = item.place.items;
  from.splice(from.indexOf(item), 1);
  place.items.push(item);
  item.place = place;
}

class Game {
  constructor(world) {
    this.rooms = new Map();
    this.items = new Map();
    this.out = [];
    let start = null;
    let capacity = DEFAULT_CAPACITY;
    for (const line of world) {
      const w = line.split(/\s+/).filter((x) => x !== "");
      if (w.length === 0) continue;
      switch (w[0]) {
        case "room":
          this.rooms.set(w[1], new Room(w[1], w.slice(2).join(" ")));
          break;
        case "dark":
          this.rooms.get(w[1]).dark = true;
          break;
        case "points":
          this.rooms.get(w[1]).points = Number(w[2]);
          break;
        case "exit":
          this.rooms.get(w[1]).exits.set(w[2], w[3]);
          break;
        case "door":
          this.rooms.get(w[1]).locked.set(w[2], w[3]);
          break;
        case "item":
          this.defineItem(w[1], w[2], w.slice(3));
          break;
        case "start":
          start = w[1];
          break;
        case "capacity":
          capacity = Number(w[1]);
          break;
      }
    }
    const room = this.rooms.get(start);
    room.visited = true;
    this.player = new Player(room, capacity);
  }

  defineItem(id, where, flags) {
    const place = this.items.get(where) ?? this.rooms.get(where);
    const item = new Item(id, place);
    for (const flag of flags) {
      const [name, value] = flag.split("=");
      switch (name) {
        case "weight":
          item.weight = Number(value);
          break;
        case "points":
          item.points = Number(value);
          break;
        case "fuel":
          item.fuel = Number(value);
          break;
        case "container":
          item.container = true;
          break;
        case "closed":
          item.open = false;
          break;
        case "fixed":
          item.fixed = true;
          break;
        case "light":
          item.light = true;
          break;
      }
    }
    place.items.push(item);
    this.items.set(id, item);
  }

  carried(item) {
    return item.outer().place === this.player;
  }

  /** Every container around the item is open and it is with the player or in the player's room. */
  present(item) {
    const { around, place } = item.outer();
    return around.every((c) => c.open) && (place === this.player || place === this.player.room);
  }

  roomLit() {
    if (!this.player.room.dark) return true;
    for (const item of this.items.values()) {
      if (item.lit && this.present(item)) return true;
    }
    return false;
  }

  reachable(id) {
    const item = this.items.get(id);
    if (item === undefined || !this.present(item)) throw new Failure("no such item");
    if (!this.carried(item) && !this.roomLit()) throw new Failure("no such item");
    return item;
  }

  carriedWeight() {
    return this.player.items.reduce((sum, item) => sum + item.totalWeight(), 0);
  }

  inInventory(id) {
    const item = this.items.get(id);
    if (item === undefined || item.place !== this.player) throw new Failure("not carried");
    return item;
  }

  container(id) {
    const item = this.reachable(id);
    if (!item.container) throw new Failure("not a container");
    return item;
  }

  lamp(id) {
    const item = this.reachable(id);
    if (!item.light) throw new Failure("not a light");
    return item;
  }

  look() {
    if (!this.roomLit()) {
      this.out.push("it is dark");
      return;
    }
    const room = this.player.room;
    const exits = DIRECTIONS.filter((d) => room.exits.has(d)).map((d) => (room.locked.has(d) ? d + "*" : d));
    this.out.push(room.title);
    this.out.push(`exits: ${exits.length > 0 ? exits.join(" ") : "none"}`);
    this.out.push(`items: ${room.items.length > 0 ? showAll(room.items) : "none"}`);
  }

  passTurn() {
    this.player.moves += 1;
    for (const item of sortedItems(this.items.values())) {
      if (!item.lit || item.fuel === null) continue;
      item.fuel -= 1;
      if (item.fuel === 0) {
        item.lit = false;
        this.out.push(`${item.id} goes out`);
      }
    }
  }

  play(line) {
    let words = line.split(/\s+/).filter((x) => x !== "");
    if (words.length === 0) return;
    if (words.length === 1 && DIRECTIONS.includes(words[0])) words = ["go", words[0]];
    const [name, ...args] = words;
    try {
      // Own properties only: "toString" and friends are not commands.
      const command = Object.hasOwn(COMMANDS, name) ? COMMANDS[name] : undefined;
      if (command === undefined || command.arity !== args.length) throw new Failure("unknown command");
      if (command.run.call(this, ...args)) this.passTurn();
    } catch (err) {
      if (!(err instanceof Failure)) throw err;
      this.out.push(`error: ${err.message}`);
    }
  }
}

/** Each command runs with the game as this and returns whether a turn passes. */
const COMMANDS = {
  look: {
    arity: 0,
    run() {
      this.look();
      return false;
    },
  },
  go: {
    arity: 1,
    run(direction) {
      const room = this.player.room;
      if (!room.exits.has(direction)) throw new Failure("no exit");
      if (room.locked.has(direction)) throw new Failure("locked");
      const next = this.rooms.get(room.exits.get(direction));
      this.player.room = next;
      if (!next.visited) {
        next.visited = true;
        this.player.score += next.points;
      }
      this.look();
      return true;
    },
  },
  take: {
    arity: 1,
    run(id) {
      const item = this.reachable(id);
      if (item.place === this.player) throw new Failure("already carried");
      if (item.fixed) throw new Failure("fixed");
      if (!this.carried(item) && this.carriedWeight() + item.totalWeight() > this.player.capacity) {
        throw new Failure("too heavy");
      }
      moveItem(item, this.player);
      if (!item.taken) {
        item.taken = true;
        this.player.score += item.points;
      }
      this.out.push(`taken ${item.id}`);
      return true;
    },
  },
  drop: {
    arity: 1,
    run(id) {
      let items;
      if (id === "all") {
        items = sortedItems(this.player.items);
        if (items.length === 0) throw new Failure("not carried");
      } else {
        items = [this.inInventory(id)];
      }
      for (const item of items) {
        moveItem(item, this.player.room);
        this.out.push(`dropped ${item.id}`);
      }
      return true;
    },
  },
  examine: {
    arity: 1,
    run(id) {
      const item = this.reachable(id);
      const parts = [item.id, `weight=${item.totalWeight()}`];
      if (item.container) parts.push(item.open ? "open" : "closed");
      if (item.light) parts.push(item.lit ? "lit" : "unlit");
      if (item.fuel !== null) parts.push(`fuel=${item.fuel}`);
      if (item.fixed) parts.push("fixed");
      this.out.push(parts.join(" "));
      return false;
    },
  },
  put: {
    arity: 3,
    run(id, word, targetId) {
      if (word !== "in") throw new Failure("unknown command");
      const item = this.inInventory(id);
      const target = this.container(targetId);
      if (!target.open) throw new Failure("closed");
      if (target === item || target.outer().around.includes(item)) throw new Failure("impossible");
      moveItem(item, target);
      this.out.push("done");
      return true;
    },
  },
  open: {
    arity: 1,
    run(id) {
      const item = this.container(id);
      if (item.open) throw new Failure("already open");
      item.open = true;
      this.out.push(`opened ${item.id}`);
      return true;
    },
  },
  close: {
    arity: 1,
    run(id) {
      const item = this.container(id);
      if (!item.open) throw new Failure("already closed");
      item.open = false;
      this.out.push(`closed ${item.id}`);
      return true;
    },
  },
  unlock: {
    arity: 1,
    run(direction) {
      const room = this.player.room;
      if (!room.exits.has(direction)) throw new Failure("no exit");
      if (!room.locked.has(direction)) throw new Failure("not locked");
      if (!this.carried(this.items.get(room.locked.get(direction)))) throw new Failure("no key");
      room.locked.delete(direction);
      this.out.push(`unlocked ${direction}`);
      return true;
    },
  },
  light: {
    arity: 1,
    run(id) {
      const item = this.lamp(id);
      if (item.lit) throw new Failure("already lit");
      if (item.fuel === 0) throw new Failure("no fuel");
      item.lit = true;
      this.out.push(`lit ${item.id}`);
      return true;
    },
  },
  extinguish: {
    arity: 1,
    run(id) {
      const item = this.lamp(id);
      if (!item.lit) throw new Failure("not lit");
      item.lit = false;
      this.out.push(`extinguished ${item.id}`);
      return true;
    },
  },
  wait: {
    arity: 0,
    run() {
      this.out.push("time passes");
      return true;
    },
  },
  inventory: {
    arity: 0,
    run() {
      const items = this.player.items;
      const listing = items.length > 0 ? showAll(items) : "nothing";
      this.out.push(`carrying: ${listing} weight=${this.carriedWeight()}/${this.player.capacity}`);
      return false;
    },
  },
  score: {
    arity: 0,
    run() {
      this.out.push(`score ${this.player.score} moves ${this.player.moves}`);
      return false;
    },
  },
};

function main() {
  const lines = fs.readFileSync(0, "utf8").split("\n");
  // A final newline ends the last line rather than starting another.
  if (lines.length > 0 && lines[lines.length - 1] === "") lines.pop();
  const split = lines.indexOf("%%");
  const game = new Game(lines.slice(0, split));
  for (const line of lines.slice(split + 1)) game.play(line);
  game.out.push(`final score ${game.player.score} moves ${game.player.moves}`);
  process.stdout.write(game.out.map((l) => l + "\n").join(""));
}

main();
