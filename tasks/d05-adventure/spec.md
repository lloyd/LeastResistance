# Add save slots and undo to a text adventure

Your workspace already holds a working program: a small text adventure engine that reads a world and then plays the commands that follow. Change it as described under **The change**. Everything the program does now and the change does not touch must keep working exactly as it does: hidden tests check old behaviour as well as new.

## What the program does now

stdin is split into lines at `\n`. The lines before the line `%%` describe the world; the lines after it are commands. Words on a line are separated by one or more spaces.

### The world

The world section is always well formed; blank lines in it are ignored. An id is one or more lowercase letters and digits; no item has the id `all`. Each line is one of:

| Line | Meaning |
|---|---|
| `room R TITLE...` | a room with id `R`; its title is the rest of the line's words joined by single spaces |
| `dark R` | room `R` is dark |
| `points R N` | entering `R` for the first time scores `N` |
| `exit R D R2` | going `D` from `R` leads to `R2`; `D` is `north`, `south`, `east`, `west`, `up` or `down` |
| `door R D K` | the exit `D` of `R` starts locked; item `K` unlocks it |
| `item I W FLAG...` | an item with id `I`, which starts in room `W`, or inside the container `W` if `W` is an item defined on an earlier line |
| `start R` | the player starts in `R` |
| `capacity N` | the most weight the player can carry (default 10) |

Item flags: `container` (it can hold items), `closed` (a container that starts closed; others start open), `fixed` (cannot be taken), `light` (it can be lit; all start unlit), `weight=N` (default 1), `points=N` (taking it the first time scores `N`; default 0) and `fuel=N` (a light that can burn `N` turns; without it a light never burns out).

### Places and reach

Every item is in exactly one place: a room, a container, or the player's inventory. An item is **carried** if it is in the inventory, directly or inside containers at any depth (open or closed). An item is **reachable** if every container around it is open and the outermost place is either the inventory or the player's room, and in the room case the room is lit. A room is **lit** unless it is dark and there is no lit light whose surrounding containers are all open and whose outermost place is the inventory or that room. The **weight** of an item is its own weight plus the weights of everything inside it, and the player carries the sum of the weights of the items directly in the inventory.

Item lists are always in byte order of ids, separated by `, `. An item is **shown** as its id, followed by `(lit)` if it is lit, followed, if it is an open container, by `[`, its contents shown in this same way, and `]` (so `box[coin, jar[]]`; a closed container is just its id).

### Commands

Blank command lines are ignored. Every other command prints one or more lines. A command that fails prints `error: <message>` and changes nothing; its checks are made in the order listed. Unknown commands, and known ones with the wrong number of words, fail with `unknown command`.

**Looking** prints `it is dark` if the room is not lit, and otherwise three lines: the room's title; `exits: ` followed by the room's exit directions in the order `north south east west up down`, separated by spaces, each followed by `*` if it is locked (or `exits: none`); and `items: ` followed by the items directly in the room, shown (or `items: none`).

| Command | Checks | Effect and output |
|---|---|---|
| `look` | | look |
| `go D`, or just `D` | `no exit`, `locked` | move to the room the exit leads to; on the first visit there, score its points; look |
| `take I` | `no such item` (I does not exist or is not reachable), `already carried` (I is directly in the inventory), `fixed`, `too heavy` (only if I is not carried: the carried weight plus I's weight would exceed the capacity) | put I directly in the inventory; the first time an item is taken, score its points; print `taken I` |
| `drop I` | `not carried` (I is not directly in the inventory) | put I in the room; print `dropped I` |
| `drop all` | `not carried` (the inventory is empty) | put every item directly in the inventory in the room, printing `dropped I` for each in byte order of ids |
| `examine I` | `no such item` | print `I weight=<its weight>`, then ` open` or ` closed` if it is a container, ` lit` or ` unlit` if it is a light, ` fuel=<fuel left>` if it has fuel, and ` fixed` if it is fixed |
| `put I in C` | `not carried` (as for drop), `no such item` (C), `not a container`, `closed`, `impossible` (C is I or inside I) | put I in C; print `done` |
| `open C`, `close C` | `no such item`, `not a container`, `already open` or `already closed` | open or close C; print `opened C` or `closed C` |
| `unlock D` | `no exit`, `not locked`, `no key` (the key item is not carried) | unlock that exit; print `unlocked D` |
| `light I` | `no such item`, `not a light`, `already lit`, `no fuel` (its fuel is 0) | light I; print `lit I` |
| `extinguish I` | `no such item`, `not a light`, `not lit` | put I out; print `extinguished I` |
| `wait` | | print `time passes` |
| `inventory` | | print `carrying: ` followed by the items directly in the inventory, shown (or `nothing`), then ` weight=<carried weight>/<capacity>` |
| `score` | | print `score <score> moves <moves>` |

**Turns.** After `go`, `take`, `drop`, `put`, `open`, `close`, `unlock`, `light`, `extinguish` and `wait` succeed, a turn passes: the move count goes up by one, and then every lit light that has fuel, in byte order of ids, loses one fuel; one that reaches 0 goes out and prints `<id> goes out`. `look`, `examine`, `inventory`, `score` and failed commands take no turn.

After the last command the program prints `final score <score> moves <moves>`.

## The change

Add three commands and a listing. A **slot** is 1 to 12 lowercase letters and digits; a `save` or `restore` whose argument is not a slot is an unknown command.

The **game state** is everything a command can change: the player's room, where every item is, which containers are open, which lights are lit and how much fuel each has, which exits are locked, which rooms have been visited, which items have been taken before, the score and the move count. Save slots and the undo history are not part of it.

| Command | Checks | Effect and output |
|---|---|---|
| `save S` | | store the current game state in slot `S`, replacing what it held; print `saved S` |
| `restore S` | `no such save` | the game state becomes the one stored in `S` (the slot keeps it, and can be restored again later); print `restored S`, then look |
| `undo` | `nothing to undo` | the game state becomes what it was just before the most recent command that can still be undone; print `undone`, then look |
| `saves` | | print `saves: ` followed by the slots in byte order, each as `S(<move count stored in it>)`, separated by `, ` (or `saves: none`) |

The commands that can be undone are those that take a turn, and successful `restore`s. Each of them, when it succeeds, records the game state from just before it; `undo` returns to the most recently recorded state and forgets it, so repeated `undo`s go further back. Only the ten most recent records are kept: when an eleventh is recorded, the oldest is forgotten. None of the four new commands takes a turn. A stored or recorded state never changes: whatever the game does afterwards, restoring or undoing to it gives exactly that state.

## Examples

### Example 1

Input:
```
room hall Great Hall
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
```

Output:
```
Great Hall
exits: down
items: box
opened box
taken lamp
it is dark
error: no such item
lit lamp
Damp Cellar
exits: east* up
items: key
taken key
unlocked east
lamp goes out
Old Vault
exits: west
items: gem
taken gem
carrying: gem, key, lamp weight=4/6
score 15 moves 8
final score 15 moves 8
```

### Example 2

Input:
```
room hall Great Hall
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
```

Output:
```
taken sack
saved a
Dusty Attic
exits: down
items: coin
taken coin
done
carrying: sack[coin] weight=2/10
restored a
Great Hall
exits: up
items: bell
carrying: sack[] weight=1/10
Dusty Attic
exits: down
items: coin
taken coin
restored a
Great Hall
exits: up
items: bell
Dusty Attic
exits: down
items: coin
Dusty Attic
exits: down
items: coin
saves: a(1)
error: no such save
final score 0 moves 2
```

### Example 3

Input:
```
room hall Great Hall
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
```

Output:
```
taken candle
lit candle
Front Porch
exits: north
items: none
candle goes out
Great Hall
exits: south
items: none
undone
Front Porch
exits: north
items: none
undone
Great Hall
exits: south
items: none
carrying: candle(lit) weight=1/10
time passes
candle goes out
undone
Great Hall
exits: south
items: none
undone
Great Hall
exits: south
items: none
undone
Great Hall
exits: south
items: candle
error: nothing to undo
score 0 moves 0
final score 0 moves 0
```
