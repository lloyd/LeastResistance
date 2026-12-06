//! A small text adventure: reads a world, then plays the commands that follow.

use std::collections::{BTreeMap, HashMap, VecDeque};
use std::io::{self, Read, Write};

const DIRECTIONS: [&str; 6] = ["north", "south", "east", "west", "up", "down"];
const DEFAULT_CAPACITY: i64 = 10;
const UNDO_DEPTH: usize = 10;

/// Where an item is. Items refer to rooms and containers by id, never by reference.
#[derive(Debug, Clone, PartialEq, Eq)]
enum Place {
    Room(String),
    Inside(String),
    Inventory,
}

#[derive(Debug, Clone)]
struct Room {
    title: String,
    dark: bool,
    points: i64,
    visited: bool,
    exits: HashMap<String, String>,
    /// Each locked exit maps to the id of the item that unlocks it.
    locked: HashMap<String, String>,
}

#[derive(Debug, Clone)]
struct Item {
    place: Place,
    weight: i64,
    points: i64,
    container: bool,
    open: bool,
    fixed: bool,
    light: bool,
    lit: bool,
    fuel: Option<i64>,
    taken: bool,
}

/// A command that cannot be carried out; it changes nothing.
#[derive(Debug)]
struct Failure(&'static str);

type Outcome = Result<bool, Failure>;

/// Everything a command can change. Items refer to places by id, so a clone shares nothing.
#[derive(Debug, Clone)]
struct Snapshot {
    rooms: HashMap<String, Room>,
    items: BTreeMap<String, Item>,
    room: String,
    score: i64,
    moves: i64,
}

fn is_slot(name: &str) -> bool {
    (1..=12).contains(&name.len()) && name.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit())
}

struct Game {
    rooms: HashMap<String, Room>,
    // A BTreeMap keeps ids in byte order for every listing.
    items: BTreeMap<String, Item>,
    room: String,
    capacity: i64,
    score: i64,
    moves: i64,
    out: Vec<String>,
    slots: BTreeMap<String, Snapshot>,
    history: VecDeque<Snapshot>,
}

fn number(text: &str) -> i64 {
    text.parse().unwrap_or(0)
}

impl Game {
    fn new(world: &[&str]) -> Game {
        let mut game = Game {
            rooms: HashMap::new(),
            items: BTreeMap::new(),
            room: String::new(),
            capacity: DEFAULT_CAPACITY,
            score: 0,
            moves: 0,
            out: Vec::new(),
            slots: BTreeMap::new(),
            history: VecDeque::new(),
        };
        for line in world {
            let words: Vec<&str> = line.split_whitespace().collect();
            if !words.is_empty() {
                game.define(&words);
            }
        }
        if let Some(room) = game.rooms.get_mut(&game.room) {
            room.visited = true;
        }
        game
    }

    fn define(&mut self, w: &[&str]) {
        match w[0] {
            "room" => {
                let room = Room {
                    title: w[2..].join(" "),
                    dark: false,
                    points: 0,
                    visited: false,
                    exits: HashMap::new(),
                    locked: HashMap::new(),
                };
                self.rooms.insert(w[1].to_string(), room);
            }
            "dark" => self.room_mut(w[1]).dark = true,
            "points" => self.room_mut(w[1]).points = number(w[2]),
            "exit" => {
                self.room_mut(w[1]).exits.insert(w[2].to_string(), w[3].to_string());
            }
            "door" => {
                self.room_mut(w[1]).locked.insert(w[2].to_string(), w[3].to_string());
            }
            "item" => self.define_item(w[1], w[2], &w[3..]),
            "start" => self.room = w[1].to_string(),
            "capacity" => self.capacity = number(w[1]),
            _ => {}
        }
    }

    fn room_mut(&mut self, id: &str) -> &mut Room {
        self.rooms.get_mut(id).expect("the world names only rooms it defines")
    }

    fn define_item(&mut self, id: &str, place: &str, flags: &[&str]) {
        let place = if self.items.contains_key(place) {
            Place::Inside(place.to_string())
        } else {
            Place::Room(place.to_string())
        };
        let mut item = Item {
            place,
            weight: 1,
            points: 0,
            container: false,
            open: true,
            fixed: false,
            light: false,
            lit: false,
            fuel: None,
            taken: false,
        };
        for flag in flags {
            let (name, value) = flag.split_once('=').unwrap_or((flag, ""));
            match name {
                "weight" => item.weight = number(value),
                "points" => item.points = number(value),
                "fuel" => item.fuel = Some(number(value)),
                "container" => item.container = true,
                "closed" => item.open = false,
                "fixed" => item.fixed = true,
                "light" => item.light = true,
                _ => {}
            }
        }
        self.items.insert(id.to_string(), item);
    }

    fn snapshot(&self) -> Snapshot {
        Snapshot {
            rooms: self.rooms.clone(),
            items: self.items.clone(),
            room: self.room.clone(),
            score: self.score,
            moves: self.moves,
        }
    }

    fn load(&mut self, snapshot: Snapshot) {
        self.rooms = snapshot.rooms;
        self.items = snapshot.items;
        self.room = snapshot.room;
        self.score = snapshot.score;
        self.moves = snapshot.moves;
    }

    fn record(&mut self, snapshot: Snapshot) {
        if self.history.len() == UNDO_DEPTH {
            self.history.pop_front();
        }
        self.history.push_back(snapshot);
    }

    fn save(&mut self, slot: &str) -> Outcome {
        if !is_slot(slot) {
            return Err(Failure("unknown command"));
        }
        let snapshot = self.snapshot();
        self.slots.insert(slot.to_string(), snapshot);
        self.emit(format!("saved {slot}"));
        Ok(false)
    }

    fn restore(&mut self, slot: &str) -> Outcome {
        if !is_slot(slot) {
            return Err(Failure("unknown command"));
        }
        let saved = self.slots.get(slot).ok_or(Failure("no such save"))?.clone();
        let before = self.snapshot();
        self.record(before);
        self.load(saved);
        self.emit(format!("restored {slot}"));
        self.look();
        Ok(false)
    }

    fn undo(&mut self) -> Outcome {
        let previous = self.history.pop_back().ok_or(Failure("nothing to undo"))?;
        self.load(previous);
        self.emit("undone".to_string());
        self.look();
        Ok(false)
    }

    fn list_saves(&mut self) -> Outcome {
        let listing: Vec<String> = self.slots.iter().map(|(name, s)| format!("{name}({})", s.moves)).collect();
        let listing = if listing.is_empty() { "none".to_string() } else { listing.join(", ") };
        self.emit(format!("saves: {listing}"));
        Ok(false)
    }

    fn emit(&mut self, line: String) {
        self.out.push(line);
    }

    fn item(&self, id: &str) -> &Item {
        &self.items[id]
    }

    /// The ids of the items directly in a place, in byte order.
    fn contents(&self, place: &Place) -> Vec<String> {
        self.items.iter().filter(|(_, it)| it.place == *place).map(|(id, _)| id.clone()).collect()
    }

    /// The containers around an item, innermost first, and the place beyond them.
    fn outer(&self, id: &str) -> (Vec<String>, Place) {
        let mut around = Vec::new();
        let mut place = self.item(id).place.clone();
        while let Place::Inside(container) = place {
            place = self.item(&container).place.clone();
            around.push(container);
        }
        (around, place)
    }

    fn carried(&self, id: &str) -> bool {
        self.outer(id).1 == Place::Inventory
    }

    /// Every container around the item is open and it is with the player or in the player's room.
    fn present(&self, id: &str) -> bool {
        let (around, outer) = self.outer(id);
        around.iter().all(|c| self.item(c).open) && (outer == Place::Inventory || outer == Place::Room(self.room.clone()))
    }

    fn room_lit(&self) -> bool {
        !self.rooms[&self.room].dark || self.items.iter().any(|(id, it)| it.lit && self.present(id))
    }

    fn reachable(&self, id: &str) -> Result<String, Failure> {
        if !self.items.contains_key(id) || !self.present(id) || (!self.carried(id) && !self.room_lit()) {
            return Err(Failure("no such item"));
        }
        Ok(id.to_string())
    }

    fn weight(&self, id: &str) -> i64 {
        let inside = Place::Inside(id.to_string());
        self.item(id).weight + self.contents(&inside).iter().map(|c| self.weight(c)).sum::<i64>()
    }

    fn carried_weight(&self) -> i64 {
        self.contents(&Place::Inventory).iter().map(|id| self.weight(id)).sum()
    }

    fn show(&self, id: &str) -> String {
        let item = self.item(id);
        let mut text = id.to_string();
        if item.lit {
            text.push_str("(lit)");
        }
        if item.container && item.open {
            text.push('[');
            text.push_str(&self.show_all(&Place::Inside(id.to_string())));
            text.push(']');
        }
        text
    }

    fn show_all(&self, place: &Place) -> String {
        self.contents(place).iter().map(|id| self.show(id)).collect::<Vec<_>>().join(", ")
    }

    fn in_inventory(&self, id: &str) -> Result<String, Failure> {
        match self.items.get(id) {
            Some(item) if item.place == Place::Inventory => Ok(id.to_string()),
            _ => Err(Failure("not carried")),
        }
    }

    fn container(&self, id: &str) -> Result<String, Failure> {
        let id = self.reachable(id)?;
        if !self.item(&id).container {
            return Err(Failure("not a container"));
        }
        Ok(id)
    }

    fn lamp(&self, id: &str) -> Result<String, Failure> {
        let id = self.reachable(id)?;
        if !self.item(&id).light {
            return Err(Failure("not a light"));
        }
        Ok(id)
    }

    fn look(&mut self) {
        if !self.room_lit() {
            self.emit("it is dark".to_string());
            return;
        }
        let room = &self.rooms[&self.room];
        let exits: Vec<String> = DIRECTIONS
            .iter()
            .filter(|d| room.exits.contains_key(**d))
            .map(|d| if room.locked.contains_key(*d) { format!("{d}*") } else { d.to_string() })
            .collect();
        let title = room.title.clone();
        let items = self.show_all(&Place::Room(self.room.clone()));
        self.emit(title);
        self.emit(format!("exits: {}", if exits.is_empty() { "none".to_string() } else { exits.join(" ") }));
        self.emit(format!("items: {}", if items.is_empty() { "none" } else { &items }));
    }

    fn go(&mut self, direction: &str) -> Outcome {
        let room = &self.rooms[&self.room];
        let to = room.exits.get(direction).ok_or(Failure("no exit"))?.clone();
        if room.locked.contains_key(direction) {
            return Err(Failure("locked"));
        }
        self.room = to;
        let room = self.rooms.get_mut(&self.room).expect("exits lead to rooms");
        if !room.visited {
            room.visited = true;
            self.score += room.points;
        }
        self.look();
        Ok(true)
    }

    fn take(&mut self, id: &str) -> Outcome {
        let id = self.reachable(id)?;
        let item = self.item(&id);
        if item.place == Place::Inventory {
            return Err(Failure("already carried"));
        }
        if item.fixed {
            return Err(Failure("fixed"));
        }
        if !self.carried(&id) && self.carried_weight() + self.weight(&id) > self.capacity {
            return Err(Failure("too heavy"));
        }
        let item = self.items.get_mut(&id).expect("reachable items exist");
        item.place = Place::Inventory;
        if !item.taken {
            item.taken = true;
            self.score += item.points;
        }
        self.emit(format!("taken {id}"));
        Ok(true)
    }

    fn drop(&mut self, id: &str) -> Outcome {
        let ids = if id == "all" {
            let all = self.contents(&Place::Inventory);
            if all.is_empty() {
                return Err(Failure("not carried"));
            }
            all
        } else {
            vec![self.in_inventory(id)?]
        };
        for id in ids {
            self.items.get_mut(&id).expect("carried items exist").place = Place::Room(self.room.clone());
            self.emit(format!("dropped {id}"));
        }
        Ok(true)
    }

    fn examine(&mut self, id: &str) -> Outcome {
        let id = self.reachable(id)?;
        let item = self.item(&id);
        let mut text = format!("{id} weight={}", self.weight(&id));
        if item.container {
            text.push_str(if item.open { " open" } else { " closed" });
        }
        if item.light {
            text.push_str(if item.lit { " lit" } else { " unlit" });
        }
        if let Some(fuel) = item.fuel {
            text.push_str(&format!(" fuel={fuel}"));
        }
        if item.fixed {
            text.push_str(" fixed");
        }
        self.emit(text);
        Ok(false)
    }

    fn put(&mut self, id: &str, word: &str, target: &str) -> Outcome {
        if word != "in" {
            return Err(Failure("unknown command"));
        }
        let id = self.in_inventory(id)?;
        let target = self.container(target)?;
        if !self.item(&target).open {
            return Err(Failure("closed"));
        }
        if target == id || self.outer(&target).0.contains(&id) {
            return Err(Failure("impossible"));
        }
        self.items.get_mut(&id).expect("carried items exist").place = Place::Inside(target);
        self.emit("done".to_string());
        Ok(true)
    }

    fn set_open(&mut self, id: &str, open: bool) -> Outcome {
        let id = self.container(id)?;
        let item = self.items.get_mut(&id).expect("reachable items exist");
        if item.open == open {
            return Err(Failure(if open { "already open" } else { "already closed" }));
        }
        item.open = open;
        self.emit(format!("{} {id}", if open { "opened" } else { "closed" }));
        Ok(true)
    }

    fn unlock(&mut self, direction: &str) -> Outcome {
        let room = &self.rooms[&self.room];
        if !room.exits.contains_key(direction) {
            return Err(Failure("no exit"));
        }
        let key = room.locked.get(direction).ok_or(Failure("not locked"))?;
        if !self.carried(key) {
            return Err(Failure("no key"));
        }
        self.rooms.get_mut(&self.room).expect("the player is in a room").locked.remove(direction);
        self.emit(format!("unlocked {direction}"));
        Ok(true)
    }

    fn set_lit(&mut self, id: &str, lit: bool) -> Outcome {
        let id = self.lamp(id)?;
        let item = self.items.get_mut(&id).expect("reachable items exist");
        if lit {
            if item.lit {
                return Err(Failure("already lit"));
            }
            if item.fuel == Some(0) {
                return Err(Failure("no fuel"));
            }
        } else if !item.lit {
            return Err(Failure("not lit"));
        }
        item.lit = lit;
        self.emit(format!("{} {id}", if lit { "lit" } else { "extinguished" }));
        Ok(true)
    }

    fn inventory(&mut self) -> Outcome {
        let listing = self.show_all(&Place::Inventory);
        let listing = if listing.is_empty() { "nothing".to_string() } else { listing };
        let line = format!("carrying: {listing} weight={}/{}", self.carried_weight(), self.capacity);
        self.emit(line);
        Ok(false)
    }

    fn pass_turn(&mut self) {
        self.moves += 1;
        let mut out = Vec::new();
        for (id, item) in self.items.iter_mut() {
            if let (true, Some(fuel)) = (item.lit, item.fuel.as_mut()) {
                *fuel -= 1;
                if *fuel == 0 {
                    item.lit = false;
                    out.push(format!("{id} goes out"));
                }
            }
        }
        self.out.extend(out);
    }

    fn dispatch(&mut self, words: &[&str]) -> Outcome {
        match words {
            ["look"] => {
                self.look();
                Ok(false)
            }
            ["go", d] => self.go(d),
            [d] if DIRECTIONS.contains(d) => self.go(d),
            ["take", id] => self.take(id),
            ["drop", id] => self.drop(id),
            ["examine", id] => self.examine(id),
            ["put", id, word, target] => self.put(id, word, target),
            ["open", id] => self.set_open(id, true),
            ["close", id] => self.set_open(id, false),
            ["unlock", d] => self.unlock(d),
            ["light", id] => self.set_lit(id, true),
            ["extinguish", id] => self.set_lit(id, false),
            ["wait"] => {
                self.emit("time passes".to_string());
                Ok(true)
            }
            ["inventory"] => self.inventory(),
            ["save", slot] => self.save(slot),
            ["restore", slot] => self.restore(slot),
            ["undo"] => self.undo(),
            ["saves"] => self.list_saves(),
            ["score"] => {
                self.emit(format!("score {} moves {}", self.score, self.moves));
                Ok(false)
            }
            _ => Err(Failure("unknown command")),
        }
    }

    fn play(&mut self, line: &str) {
        let words: Vec<&str> = line.split_whitespace().collect();
        if words.is_empty() {
            return;
        }
        let before = self.snapshot();
        match self.dispatch(&words) {
            Ok(true) => {
                self.record(before);
                self.pass_turn();
            }
            Ok(false) => {}
            Err(Failure(message)) => self.emit(format!("error: {message}")),
        }
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).expect("stdin is readable UTF-8");
    // A final newline ends the last line rather than starting another.
    let lines: Vec<&str> = input.strip_suffix('\n').unwrap_or(&input).split('\n').collect();
    let split = lines.iter().position(|l| *l == "%%").unwrap_or(lines.len());
    let mut game = Game::new(&lines[..split]);
    for line in lines.iter().skip(split + 1) {
        game.play(line);
    }
    let last = format!("final score {} moves {}", game.score, game.moves);
    game.emit(last);
    let stdout = io::stdout();
    let mut out = io::BufWriter::new(stdout.lock());
    for line in &game.out {
        writeln!(out, "{line}").expect("stdout is writable");
    }
}
