// A small text adventure: reads a world, then plays the commands that follow.
#include <algorithm>
#include <array>
#include <deque>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

constexpr std::array<std::string_view, 6> kDirections{"north", "south", "east", "west", "up", "down"};
constexpr int kDefaultCapacity = 10;
constexpr std::size_t kUndoDepth = 10;

bool is_slot(std::string_view name) {
    return !name.empty() && name.size() <= 12 &&
           std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); });
}

bool is_direction(std::string_view word) {
    return std::find(kDirections.begin(), kDirections.end(), word) != kDirections.end();
}

std::vector<std::string> split(const std::string &line) {
    std::vector<std::string> words;
    for (std::size_t at = 0; (at = line.find_first_not_of(" \t", at)) != std::string::npos;) {
        std::size_t end = line.find_first_of(" \t", at);
        words.push_back(line.substr(at, end - at));
        at = end;
    }
    return words;
}

// A command that cannot be carried out; it changes nothing.
struct Failure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Where an item is: the kind of place and, for rooms and containers, its id.
struct Place {
    enum Kind { kRoom, kInside, kInventory } kind = kRoom;
    std::string id;

    bool operator==(const Place &) const = default;
};

struct Room {
    std::string title;
    bool dark = false;
    int points = 0;
    bool visited = false;
    std::map<std::string, std::string> exits;
    // Each locked exit maps to the id of the item that unlocks it.
    std::map<std::string, std::string> locked;
};

struct Item {
    Place place;  // by id, so copying the maps below copies the whole state
    int weight = 1;
    int points = 0;
    bool container = false;
    bool open = true;
    bool fixed = false;
    bool light = false;
    bool lit = false;
    std::optional<int> fuel;
    bool taken = false;
};

class Game {
  public:
    explicit Game(const std::vector<std::string> &world) {
        for (const auto &line : world) {
            auto w = split(line);
            if (!w.empty()) define(w);
        }
        rooms_.at(room_).visited = true;
    }

    void play(const std::string &line) {
        auto words = split(line);
        if (words.empty()) return;
        if (words.size() == 1 && is_direction(words[0])) words.insert(words.begin(), "go");
        try {
            auto command = commands().find(words[0]);
            if (command == commands().end() || command->second.first != words.size() - 1) {
                throw Failure("unknown command");
            }
            Snapshot before = capture();
            if (command->second.second(*this, std::vector<std::string>(words.begin() + 1, words.end()))) {
                record(std::move(before));
                pass_turn();
            }
        } catch (const Failure &failure) {
            out_.push_back(std::string("error: ") + failure.what());
        }
    }

    std::vector<std::string> finish() {
        out_.push_back("final score " + std::to_string(score_) + " moves " + std::to_string(moves_));
        return std::move(out_);
    }

  private:
    // Everything a command can change; its members are values, so a copy shares nothing.
    struct Snapshot {
        std::map<std::string, Room> rooms;
        std::map<std::string, Item> items;
        std::string room;
        int score;
        int moves;
    };

    Snapshot capture() const { return {rooms_, items_, room_, score_, moves_}; }

    void load(Snapshot snapshot) {
        rooms_ = std::move(snapshot.rooms);
        items_ = std::move(snapshot.items);
        room_ = std::move(snapshot.room);
        score_ = snapshot.score;
        moves_ = snapshot.moves;
    }

    void record(Snapshot snapshot) {
        if (history_.size() == kUndoDepth) history_.pop_front();
        history_.push_back(std::move(snapshot));
    }

    bool save(const std::string &slot) {
        if (!is_slot(slot)) throw Failure("unknown command");
        slots_[slot] = capture();
        out_.push_back("saved " + slot);
        return false;
    }

    bool restore(const std::string &slot) {
        if (!is_slot(slot)) throw Failure("unknown command");
        auto saved = slots_.find(slot);
        if (saved == slots_.end()) throw Failure("no such save");
        record(capture());
        load(saved->second);
        out_.push_back("restored " + slot);
        look();
        return false;
    }

    bool undo() {
        if (history_.empty()) throw Failure("nothing to undo");
        load(std::move(history_.back()));
        history_.pop_back();
        out_.push_back("undone");
        look();
        return false;
    }

    bool list_saves() {
        std::string list;
        for (const auto &[name, snapshot] : slots_) {
            list += (list.empty() ? "" : ", ") + name + "(" + std::to_string(snapshot.moves) + ")";
        }
        out_.push_back("saves: " + (list.empty() ? "none" : list));
        return false;
    }

    using Args = std::vector<std::string>;
    // Each command gets its arguments and returns whether a turn passes.
    using Handler = std::function<bool(Game &, const Args &)>;

    static const std::unordered_map<std::string, std::pair<std::size_t, Handler>> &commands() {
        static const std::unordered_map<std::string, std::pair<std::size_t, Handler>> table{
            {"look", {0, [](Game &g, const Args &) { return g.look(); }}},
            {"go", {1, [](Game &g, const Args &a) { return g.go(a[0]); }}},
            {"take", {1, [](Game &g, const Args &a) { return g.take(a[0]); }}},
            {"drop", {1, [](Game &g, const Args &a) { return g.drop(a[0]); }}},
            {"examine", {1, [](Game &g, const Args &a) { return g.examine(a[0]); }}},
            {"put", {3, [](Game &g, const Args &a) { return g.put(a[0], a[1], a[2]); }}},
            {"open", {1, [](Game &g, const Args &a) { return g.set_open(a[0], true); }}},
            {"close", {1, [](Game &g, const Args &a) { return g.set_open(a[0], false); }}},
            {"unlock", {1, [](Game &g, const Args &a) { return g.unlock(a[0]); }}},
            {"light", {1, [](Game &g, const Args &a) { return g.set_lit(a[0], true); }}},
            {"extinguish", {1, [](Game &g, const Args &a) { return g.set_lit(a[0], false); }}},
            {"wait", {0, [](Game &g, const Args &) { return g.wait(); }}},
            {"inventory", {0, [](Game &g, const Args &) { return g.inventory(); }}},
            {"score", {0, [](Game &g, const Args &) { return g.show_score(); }}},
            {"save", {1, [](Game &g, const Args &a) { return g.save(a[0]); }}},
            {"restore", {1, [](Game &g, const Args &a) { return g.restore(a[0]); }}},
            {"undo", {0, [](Game &g, const Args &) { return g.undo(); }}},
            {"saves", {0, [](Game &g, const Args &) { return g.list_saves(); }}},
        };
        return table;
    }

    void define(const std::vector<std::string> &w) {
        const std::string &kind = w[0];
        if (kind == "room") {
            std::string title;
            for (std::size_t i = 2; i < w.size(); ++i) title += (i > 2 ? " " : "") + w[i];
            rooms_[w[1]].title = title;
        } else if (kind == "dark") {
            rooms_.at(w[1]).dark = true;
        } else if (kind == "points") {
            rooms_.at(w[1]).points = std::stoi(w[2]);
        } else if (kind == "exit") {
            rooms_.at(w[1]).exits[w[2]] = w[3];
        } else if (kind == "door") {
            rooms_.at(w[1]).locked[w[2]] = w[3];
        } else if (kind == "item") {
            define_item(w);
        } else if (kind == "start") {
            room_ = w[1];
        } else if (kind == "capacity") {
            capacity_ = std::stoi(w[1]);
        }
    }

    void define_item(const std::vector<std::string> &w) {
        Item item;
        item.place = items_.contains(w[2]) ? Place{Place::kInside, w[2]} : Place{Place::kRoom, w[2]};
        for (std::size_t i = 3; i < w.size(); ++i) {
            std::size_t eq = w[i].find('=');
            std::string name = w[i].substr(0, eq);
            if (name == "weight") item.weight = std::stoi(w[i].substr(eq + 1));
            else if (name == "points") item.points = std::stoi(w[i].substr(eq + 1));
            else if (name == "fuel") item.fuel = std::stoi(w[i].substr(eq + 1));
            else if (name == "container") item.container = true;
            else if (name == "closed") item.open = false;
            else if (name == "fixed") item.fixed = true;
            else if (name == "light") item.light = true;
        }
        items_[w[1]] = item;
    }

    // Ids of the items directly in a place; the map keeps them in byte order.
    std::vector<std::string> contents(const Place &place) const {
        std::vector<std::string> ids;
        for (const auto &[id, item] : items_) {
            if (item.place == place) ids.push_back(id);
        }
        return ids;
    }

    // The containers around an item, innermost first, and the place beyond them.
    std::pair<std::vector<std::string>, Place> outer(const std::string &id) const {
        std::vector<std::string> around;
        Place place = items_.at(id).place;
        while (place.kind == Place::kInside) {
            around.push_back(place.id);
            place = items_.at(place.id).place;
        }
        return {around, place};
    }

    bool carried(const std::string &id) const { return outer(id).second.kind == Place::kInventory; }

    // Every container around the item is open and it is with the player or in the player's room.
    bool present(const std::string &id) const {
        auto [around, place] = outer(id);
        bool all_open = std::all_of(around.begin(), around.end(), [&](const auto &c) { return items_.at(c).open; });
        return all_open && (place.kind == Place::kInventory || place == Place{Place::kRoom, room_});
    }

    bool room_lit() const {
        if (!rooms_.at(room_).dark) return true;
        return std::any_of(items_.begin(), items_.end(),
                           [&](const auto &entry) { return entry.second.lit && present(entry.first); });
    }

    Item &reachable(const std::string &id) {
        auto it = items_.find(id);
        if (it == items_.end() || !present(id) || (!carried(id) && !room_lit())) throw Failure("no such item");
        return it->second;
    }

    int weight(const std::string &id) const {
        int total = items_.at(id).weight;
        for (const auto &inner : contents({Place::kInside, id})) total += weight(inner);
        return total;
    }

    int carried_weight() const {
        int total = 0;
        for (const auto &id : contents({Place::kInventory, ""})) total += weight(id);
        return total;
    }

    std::string show(const std::string &id) const {
        const Item &item = items_.at(id);
        std::string text = id + (item.lit ? "(lit)" : "");
        if (item.container && item.open) text += "[" + show_all({Place::kInside, id}) + "]";
        return text;
    }

    std::string show_all(const Place &place) const {
        std::string text;
        for (const auto &id : contents(place)) text += (text.empty() ? "" : ", ") + show(id);
        return text;
    }

    Item &in_inventory(const std::string &id) {
        auto it = items_.find(id);
        if (it == items_.end() || it->second.place.kind != Place::kInventory) throw Failure("not carried");
        return it->second;
    }

    Item &container(const std::string &id) {
        Item &item = reachable(id);
        if (!item.container) throw Failure("not a container");
        return item;
    }

    Item &lamp(const std::string &id) {
        Item &item = reachable(id);
        if (!item.light) throw Failure("not a light");
        return item;
    }

    bool look() {
        if (!room_lit()) {
            out_.push_back("it is dark");
            return false;
        }
        const Room &room = rooms_.at(room_);
        std::string exits;
        for (auto d : kDirections) {
            std::string dir(d);
            if (!room.exits.contains(dir)) continue;
            exits += (exits.empty() ? "" : " ") + dir + (room.locked.contains(dir) ? "*" : "");
        }
        std::string list = show_all({Place::kRoom, room_});
        out_.push_back(room.title);
        out_.push_back("exits: " + (exits.empty() ? "none" : exits));
        out_.push_back("items: " + (list.empty() ? "none" : list));
        return false;
    }

    bool go(const std::string &direction) {
        const Room &room = rooms_.at(room_);
        auto exit = room.exits.find(direction);
        if (exit == room.exits.end()) throw Failure("no exit");
        if (room.locked.contains(direction)) throw Failure("locked");
        room_ = exit->second;
        Room &next = rooms_.at(room_);
        if (!next.visited) {
            next.visited = true;
            score_ += next.points;
        }
        look();
        return true;
    }

    bool take(const std::string &id) {
        Item &item = reachable(id);
        if (item.place.kind == Place::kInventory) throw Failure("already carried");
        if (item.fixed) throw Failure("fixed");
        if (!carried(id) && carried_weight() + weight(id) > capacity_) throw Failure("too heavy");
        item.place = {Place::kInventory, ""};
        if (!item.taken) {
            item.taken = true;
            score_ += item.points;
        }
        out_.push_back("taken " + id);
        return true;
    }

    bool drop(const std::string &id) {
        std::vector<std::string> ids;
        if (id == "all") {
            ids = contents({Place::kInventory, ""});
            if (ids.empty()) throw Failure("not carried");
        } else {
            in_inventory(id);
            ids.push_back(id);
        }
        for (const auto &each : ids) {
            items_.at(each).place = {Place::kRoom, room_};
            out_.push_back("dropped " + each);
        }
        return true;
    }

    bool examine(const std::string &id) {
        const Item &item = reachable(id);
        std::string text = id + " weight=" + std::to_string(weight(id));
        if (item.container) text += item.open ? " open" : " closed";
        if (item.light) text += item.lit ? " lit" : " unlit";
        if (item.fuel) text += " fuel=" + std::to_string(*item.fuel);
        if (item.fixed) text += " fixed";
        out_.push_back(text);
        return false;
    }

    bool put(const std::string &id, const std::string &word, const std::string &target) {
        if (word != "in") throw Failure("unknown command");
        Item &item = in_inventory(id);
        const Item &box = container(target);
        if (!box.open) throw Failure("closed");
        auto around = outer(target).first;
        if (target == id || std::find(around.begin(), around.end(), id) != around.end()) throw Failure("impossible");
        item.place = {Place::kInside, target};
        out_.push_back("done");
        return true;
    }

    bool set_open(const std::string &id, bool open) {
        Item &item = container(id);
        if (item.open == open) throw Failure(open ? "already open" : "already closed");
        item.open = open;
        out_.push_back((open ? "opened " : "closed ") + id);
        return true;
    }

    bool unlock(const std::string &direction) {
        Room &room = rooms_.at(room_);
        if (!room.exits.contains(direction)) throw Failure("no exit");
        auto lock = room.locked.find(direction);
        if (lock == room.locked.end()) throw Failure("not locked");
        if (!carried(lock->second)) throw Failure("no key");
        room.locked.erase(lock);
        out_.push_back("unlocked " + direction);
        return true;
    }

    bool set_lit(const std::string &id, bool lit) {
        Item &item = lamp(id);
        if (lit) {
            if (item.lit) throw Failure("already lit");
            if (item.fuel == 0) throw Failure("no fuel");
        } else if (!item.lit) {
            throw Failure("not lit");
        }
        item.lit = lit;
        out_.push_back((lit ? "lit " : "extinguished ") + id);
        return true;
    }

    bool wait() {
        out_.push_back("time passes");
        return true;
    }

    bool inventory() {
        std::string list = show_all({Place::kInventory, ""});
        out_.push_back("carrying: " + (list.empty() ? "nothing" : list) + " weight=" + std::to_string(carried_weight()) +
                       "/" + std::to_string(capacity_));
        return false;
    }

    bool show_score() {
        out_.push_back("score " + std::to_string(score_) + " moves " + std::to_string(moves_));
        return false;
    }

    void pass_turn() {
        ++moves_;
        for (auto &[id, item] : items_) {
            if (!item.lit || !item.fuel) continue;
            if (--*item.fuel == 0) {
                item.lit = false;
                out_.push_back(id + " goes out");
            }
        }
    }

    std::map<std::string, Room> rooms_;
    std::map<std::string, Item> items_;
    std::string room_;
    int capacity_ = kDefaultCapacity;
    int score_ = 0;
    int moves_ = 0;
    std::vector<std::string> out_;
    std::map<std::string, Snapshot> slots_;
    std::deque<Snapshot> history_;
};

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::vector<std::string> world;
    std::string line;
    while (std::getline(std::cin, line) && line != "%%") world.push_back(line);
    Game game(world);
    while (std::getline(std::cin, line)) game.play(line);
    for (const auto &out : game.finish()) std::cout << out << '\n';
    return 0;
}
