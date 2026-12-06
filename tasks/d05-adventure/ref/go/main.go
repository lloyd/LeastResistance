// Command adventure reads a world and then plays the commands that follow.
package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"maps"
	"os"
	"regexp"
	"sort"
	"strconv"
	"strings"
)

var directions = []string{"north", "south", "east", "west", "up", "down"}

const (
	defaultCapacity = 10
	undoDepth       = 10
)

var slotRe = regexp.MustCompile(`^[a-z0-9]{1,12}$`)

// A place holds items: a room, a container item, or the player's inventory.
type place interface {
	contents() *[]*Item
}

type Room struct {
	id      string
	title   string
	dark    bool
	points  int
	visited bool
	exits   map[string]string
	// Each locked exit maps to the id of the item that unlocks it.
	locked map[string]string
	items  []*Item
}

func (r *Room) contents() *[]*Item { return &r.items }

type Player struct {
	room     *Room
	capacity int
	score    int
	moves    int
	items    []*Item
}

func (p *Player) contents() *[]*Item { return &p.items }

type Item struct {
	id        string
	at        place
	weight    int
	points    int
	container bool
	open      bool
	fixed     bool
	light     bool
	lit       bool
	hasFuel   bool
	fuel      int
	taken     bool
	items     []*Item
}

func (it *Item) contents() *[]*Item { return &it.items }

func (it *Item) totalWeight() int {
	w := it.weight
	for _, inner := range it.items {
		w += inner.totalWeight()
	}
	return w
}

// outer returns the containers around the item, innermost first, and the room or player beyond them.
func (it *Item) outer() ([]*Item, place) {
	var around []*Item
	p := it.at
	for {
		c, ok := p.(*Item)
		if !ok {
			return around, p
		}
		around = append(around, c)
		p = c.at
	}
}

func (it *Item) show() string {
	text := it.id
	if it.lit {
		text += "(lit)"
	}
	if it.container && it.open {
		text += "[" + showAll(it.items) + "]"
	}
	return text
}

func sortedItems(items []*Item) []*Item {
	out := append([]*Item(nil), items...)
	sort.Slice(out, func(i, j int) bool { return out[i].id < out[j].id })
	return out
}

func showAll(items []*Item) string {
	var parts []string
	for _, it := range sortedItems(items) {
		parts = append(parts, it.show())
	}
	return strings.Join(parts, ", ")
}

func moveItem(it *Item, to place) {
	from := it.at.contents()
	for i, x := range *from {
		if x == it {
			*from = append((*from)[:i], (*from)[i+1:]...)
			break
		}
	}
	*to.contents() = append(*to.contents(), it)
	it.at = to
}

// state is everything a command can change.
type state struct {
	rooms  map[string]*Room
	items  map[string]*Item
	player *Player
}

// clone copies the whole object graph. Copying the structs alone would leave the
// copies sharing maps, slices and pointers with the original, so every link is
// rebuilt to point into the copy.
func (s *state) clone() *state {
	c := &state{rooms: make(map[string]*Room, len(s.rooms)), items: make(map[string]*Item, len(s.items))}
	for id, r := range s.rooms {
		nr := *r
		nr.exits = maps.Clone(r.exits)
		nr.locked = maps.Clone(r.locked)
		c.rooms[id] = &nr
	}
	for id, it := range s.items {
		ni := *it
		c.items[id] = &ni
	}
	np := *s.player
	np.room = c.rooms[s.player.room.id]
	c.player = &np
	relink := func(items []*Item) []*Item {
		out := make([]*Item, len(items))
		for i, it := range items {
			out[i] = c.items[it.id]
		}
		return out
	}
	for _, r := range c.rooms {
		r.items = relink(r.items)
	}
	np.items = relink(np.items)
	for _, it := range c.items {
		it.items = relink(it.items)
		switch at := it.at.(type) {
		case *Room:
			it.at = c.rooms[at.id]
		case *Item:
			it.at = c.items[at.id]
		default:
			it.at = c.player
		}
	}
	return c
}

type game struct {
	state
	slots   map[string]*state
	history []*state
	out     []string
}

func (g *game) snapshot() *state { return g.state.clone() }

func (g *game) record(s *state) {
	g.history = append(g.history, s)
	if len(g.history) > undoDepth {
		g.history = g.history[len(g.history)-undoDepth:]
	}
}

func atoi(s string) int {
	n, _ := strconv.Atoi(s)
	return n
}

func newGame(world []string) *game {
	g := &game{state: state{rooms: map[string]*Room{}, items: map[string]*Item{}}, slots: map[string]*state{}}
	start, capacity := "", defaultCapacity
	for _, line := range world {
		w := strings.Fields(line)
		if len(w) == 0 {
			continue
		}
		switch w[0] {
		case "room":
			g.rooms[w[1]] = &Room{id: w[1], title: strings.Join(w[2:], " "), exits: map[string]string{},
				locked: map[string]string{}}
		case "dark":
			g.rooms[w[1]].dark = true
		case "points":
			g.rooms[w[1]].points = atoi(w[2])
		case "exit":
			g.rooms[w[1]].exits[w[2]] = w[3]
		case "door":
			g.rooms[w[1]].locked[w[2]] = w[3]
		case "item":
			g.defineItem(w[1], w[2], w[3:])
		case "start":
			start = w[1]
		case "capacity":
			capacity = atoi(w[1])
		}
	}
	room := g.rooms[start]
	room.visited = true
	g.player = &Player{room: room, capacity: capacity}
	return g
}

func (g *game) defineItem(id, where string, flags []string) {
	var at place = g.rooms[where]
	if c, ok := g.items[where]; ok {
		at = c
	}
	it := &Item{id: id, at: at, weight: 1, open: true}
	for _, flag := range flags {
		name, value, _ := strings.Cut(flag, "=")
		switch name {
		case "weight":
			it.weight = atoi(value)
		case "points":
			it.points = atoi(value)
		case "fuel":
			it.hasFuel, it.fuel = true, atoi(value)
		case "container":
			it.container = true
		case "closed":
			it.open = false
		case "fixed":
			it.fixed = true
		case "light":
			it.light = true
		}
	}
	*at.contents() = append(*at.contents(), it)
	g.items[id] = it
}

func (g *game) emit(format string, args ...any) {
	g.out = append(g.out, fmt.Sprintf(format, args...))
}

// failure is a command that cannot be carried out; it changes nothing.
type failure string

func (f failure) Error() string { return string(f) }

func (g *game) carried(it *Item) bool {
	_, outer := it.outer()
	return outer == place(g.player)
}

// present reports whether every container around the item is open and it is with the player or in the room.
func (g *game) present(it *Item) bool {
	around, outer := it.outer()
	for _, c := range around {
		if !c.open {
			return false
		}
	}
	return outer == place(g.player) || outer == place(g.player.room)
}

func (g *game) roomLit() bool {
	if !g.player.room.dark {
		return true
	}
	for _, it := range g.items {
		if it.lit && g.present(it) {
			return true
		}
	}
	return false
}

func (g *game) reachable(id string) (*Item, error) {
	it, ok := g.items[id]
	if !ok || !g.present(it) {
		return nil, failure("no such item")
	}
	if !g.carried(it) && !g.roomLit() {
		return nil, failure("no such item")
	}
	return it, nil
}

func (g *game) carriedWeight() int {
	total := 0
	for _, it := range g.player.items {
		total += it.totalWeight()
	}
	return total
}

func (g *game) inInventory(id string) (*Item, error) {
	it, ok := g.items[id]
	if !ok || it.at != place(g.player) {
		return nil, failure("not carried")
	}
	return it, nil
}

func (g *game) container(id string) (*Item, error) {
	it, err := g.reachable(id)
	if err != nil {
		return nil, err
	}
	if !it.container {
		return nil, failure("not a container")
	}
	return it, nil
}

func (g *game) lamp(id string) (*Item, error) {
	it, err := g.reachable(id)
	if err != nil {
		return nil, err
	}
	if !it.light {
		return nil, failure("not a light")
	}
	return it, nil
}

// A command gets its arguments and reports whether a turn passes.
type command struct {
	arity int
	run   func(g *game, args []string) (bool, error)
}

var commands = map[string]command{
	"look":       {0, func(g *game, _ []string) (bool, error) { g.look(); return false, nil }},
	"go":         {1, (*game).goDir},
	"take":       {1, (*game).take},
	"drop":       {1, (*game).drop},
	"examine":    {1, (*game).examine},
	"put":        {3, (*game).put},
	"open":       {1, func(g *game, a []string) (bool, error) { return g.setOpen(a[0], true) }},
	"close":      {1, func(g *game, a []string) (bool, error) { return g.setOpen(a[0], false) }},
	"unlock":     {1, (*game).unlock},
	"light":      {1, (*game).lightUp},
	"extinguish": {1, (*game).extinguish},
	"wait":       {0, func(g *game, _ []string) (bool, error) { g.emit("time passes"); return true, nil }},
	"inventory":  {0, (*game).inventory},
	"score": {0, func(g *game, _ []string) (bool, error) {
		g.emit("score %d moves %d", g.player.score, g.player.moves)
		return false, nil
	}},
	"save":    {1, (*game).save},
	"restore": {1, (*game).restore},
	"undo":    {0, (*game).undo},
	"saves":   {0, (*game).listSaves},
}

// undoable says which commands record the state before them; restore records its own.
func undoable(name string) bool {
	switch name {
	case "save", "restore", "undo", "saves":
		return false
	}
	return true
}

func (g *game) save(args []string) (bool, error) {
	if !slotRe.MatchString(args[0]) {
		return false, failure("unknown command")
	}
	g.slots[args[0]] = g.snapshot()
	g.emit("saved %s", args[0])
	return false, nil
}

func (g *game) restore(args []string) (bool, error) {
	if !slotRe.MatchString(args[0]) {
		return false, failure("unknown command")
	}
	saved, ok := g.slots[args[0]]
	if !ok {
		return false, failure("no such save")
	}
	g.record(g.snapshot())
	// The slot keeps its own copy, so it can be restored again later.
	g.state = *saved.clone()
	g.emit("restored %s", args[0])
	g.look()
	return false, nil
}

func (g *game) undo(_ []string) (bool, error) {
	n := len(g.history)
	if n == 0 {
		return false, failure("nothing to undo")
	}
	g.state = *g.history[n-1]
	g.history = g.history[:n-1]
	g.emit("undone")
	g.look()
	return false, nil
}

func (g *game) listSaves(_ []string) (bool, error) {
	names := make([]string, 0, len(g.slots))
	for name := range g.slots {
		names = append(names, name)
	}
	if len(names) == 0 {
		g.emit("saves: none")
		return false, nil
	}
	sort.Strings(names)
	for i, name := range names {
		names[i] = fmt.Sprintf("%s(%d)", name, g.slots[name].player.moves)
	}
	g.emit("saves: %s", strings.Join(names, ", "))
	return false, nil
}

func (g *game) look() {
	if !g.roomLit() {
		g.emit("it is dark")
		return
	}
	room := g.player.room
	var exits []string
	for _, d := range directions {
		if _, ok := room.exits[d]; ok {
			if _, locked := room.locked[d]; locked {
				d += "*"
			}
			exits = append(exits, d)
		}
	}
	g.emit("%s", room.title)
	if len(exits) == 0 {
		g.emit("exits: none")
	} else {
		g.emit("exits: %s", strings.Join(exits, " "))
	}
	if len(room.items) == 0 {
		g.emit("items: none")
	} else {
		g.emit("items: %s", showAll(room.items))
	}
}

func (g *game) goDir(args []string) (bool, error) {
	room, d := g.player.room, args[0]
	to, ok := room.exits[d]
	if !ok {
		return false, failure("no exit")
	}
	if _, locked := room.locked[d]; locked {
		return false, failure("locked")
	}
	g.player.room = g.rooms[to]
	if !g.player.room.visited {
		g.player.room.visited = true
		g.player.score += g.player.room.points
	}
	g.look()
	return true, nil
}

func (g *game) take(args []string) (bool, error) {
	it, err := g.reachable(args[0])
	if err != nil {
		return false, err
	}
	if it.at == place(g.player) {
		return false, failure("already carried")
	}
	if it.fixed {
		return false, failure("fixed")
	}
	if !g.carried(it) && g.carriedWeight()+it.totalWeight() > g.player.capacity {
		return false, failure("too heavy")
	}
	moveItem(it, g.player)
	if !it.taken {
		it.taken = true
		g.player.score += it.points
	}
	g.emit("taken %s", it.id)
	return true, nil
}

func (g *game) drop(args []string) (bool, error) {
	var items []*Item
	if args[0] == "all" {
		if items = sortedItems(g.player.items); len(items) == 0 {
			return false, failure("not carried")
		}
	} else {
		it, err := g.inInventory(args[0])
		if err != nil {
			return false, err
		}
		items = []*Item{it}
	}
	for _, it := range items {
		moveItem(it, g.player.room)
		g.emit("dropped %s", it.id)
	}
	return true, nil
}

func (g *game) examine(args []string) (bool, error) {
	it, err := g.reachable(args[0])
	if err != nil {
		return false, err
	}
	parts := []string{it.id, fmt.Sprintf("weight=%d", it.totalWeight())}
	if it.container {
		parts = append(parts, map[bool]string{true: "open", false: "closed"}[it.open])
	}
	if it.light {
		parts = append(parts, map[bool]string{true: "lit", false: "unlit"}[it.lit])
	}
	if it.hasFuel {
		parts = append(parts, fmt.Sprintf("fuel=%d", it.fuel))
	}
	if it.fixed {
		parts = append(parts, "fixed")
	}
	g.emit("%s", strings.Join(parts, " "))
	return false, nil
}

func (g *game) put(args []string) (bool, error) {
	if args[1] != "in" {
		return false, failure("unknown command")
	}
	it, err := g.inInventory(args[0])
	if err != nil {
		return false, err
	}
	target, err := g.container(args[2])
	if err != nil {
		return false, err
	}
	if !target.open {
		return false, failure("closed")
	}
	around, _ := target.outer()
	for _, c := range append(around, target) {
		if c == it {
			return false, failure("impossible")
		}
	}
	moveItem(it, target)
	g.emit("done")
	return true, nil
}

func (g *game) setOpen(id string, open bool) (bool, error) {
	it, err := g.container(id)
	if err != nil {
		return false, err
	}
	if it.open == open {
		if open {
			return false, failure("already open")
		}
		return false, failure("already closed")
	}
	it.open = open
	if open {
		g.emit("opened %s", id)
	} else {
		g.emit("closed %s", id)
	}
	return true, nil
}

func (g *game) unlock(args []string) (bool, error) {
	room, d := g.player.room, args[0]
	if _, ok := room.exits[d]; !ok {
		return false, failure("no exit")
	}
	key, locked := room.locked[d]
	if !locked {
		return false, failure("not locked")
	}
	if !g.carried(g.items[key]) {
		return false, failure("no key")
	}
	delete(room.locked, d)
	g.emit("unlocked %s", d)
	return true, nil
}

func (g *game) lightUp(args []string) (bool, error) {
	it, err := g.lamp(args[0])
	if err != nil {
		return false, err
	}
	if it.lit {
		return false, failure("already lit")
	}
	if it.hasFuel && it.fuel == 0 {
		return false, failure("no fuel")
	}
	it.lit = true
	g.emit("lit %s", it.id)
	return true, nil
}

func (g *game) extinguish(args []string) (bool, error) {
	it, err := g.lamp(args[0])
	if err != nil {
		return false, err
	}
	if !it.lit {
		return false, failure("not lit")
	}
	it.lit = false
	g.emit("extinguished %s", it.id)
	return true, nil
}

func (g *game) inventory(_ []string) (bool, error) {
	listing := "nothing"
	if len(g.player.items) > 0 {
		listing = showAll(g.player.items)
	}
	g.emit("carrying: %s weight=%d/%d", listing, g.carriedWeight(), g.player.capacity)
	return false, nil
}

func (g *game) passTurn() {
	g.player.moves++
	ids := make([]string, 0, len(g.items))
	for id := range g.items {
		ids = append(ids, id)
	}
	sort.Strings(ids)
	for _, id := range ids {
		it := g.items[id]
		if it.lit && it.hasFuel {
			it.fuel--
			if it.fuel == 0 {
				it.lit = false
				g.emit("%s goes out", id)
			}
		}
	}
}

func (g *game) play(line string) {
	words := strings.Fields(line)
	if len(words) == 0 {
		return
	}
	if len(words) == 1 {
		for _, d := range directions {
			if words[0] == d {
				words = []string{"go", d}
			}
		}
	}
	cmd, ok := commands[words[0]]
	var turn bool
	var err error = failure("unknown command")
	var before *state
	if ok && len(words)-1 == cmd.arity {
		if undoable(words[0]) {
			before = g.snapshot()
		}
		turn, err = cmd.run(g, words[1:])
	}
	var f failure
	switch {
	case errors.As(err, &f):
		g.emit("error: %s", f)
	case err != nil:
		panic(err)
	case turn:
		g.record(before)
		g.passTurn()
	}
}

func main() {
	data, err := io.ReadAll(bufio.NewReader(os.Stdin))
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	lines := strings.Split(string(data), "\n")
	// A final newline ends the last line rather than starting another.
	if n := len(lines); n > 0 && lines[n-1] == "" {
		lines = lines[:n-1]
	}
	split := 0
	for split < len(lines) && lines[split] != "%%" {
		split++
	}
	g := newGame(lines[:split])
	for _, line := range lines[min(split+1, len(lines)):] {
		g.play(line)
	}
	g.emit("final score %d moves %d", g.player.score, g.player.moves)
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, s := range g.out {
		fmt.Fprintln(w, s)
	}
}
