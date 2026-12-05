#include <algorithm>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "liftlog.hpp"

constexpr std::int64_t kMaxDay = 100000;

class Editor {
  public:
    Editor(liftlog::Client &client, std::string token, std::int64_t me) : client_(client), token_(std::move(token)), me_(me) {}

    std::vector<std::string> shift(std::int64_t first, std::int64_t last, std::int64_t n) {
        const std::string head = "shift " + std::to_string(first) + " " + std::to_string(last) + " " + std::to_string(n);
        std::vector<liftlog::Workout> todo;
        try {
            todo = workouts(first, last);
        } catch (const liftlog::Invalid &) {
            return {head + ": bad range"};
        }
        // Where each workout that could clash is now: those being moved and
        // those already on a day they could move to.
        std::map<std::int64_t, std::pair<std::int64_t, std::string>> at;
        for (const auto &w : todo) at[w.id] = {w.day, w.title};
        const std::int64_t lo = std::max<std::int64_t>(0, first + n), hi = std::min(kMaxDay, last + n);
        if (lo <= hi)
            for (const auto &w : workouts(lo, hi)) at[w.id] = {w.day, w.title};
        std::sort(todo.begin(), todo.end(), [n](const liftlog::Workout &a, const liftlog::Workout &b) {
            return n > 0 ? std::pair(a.day, a.id) > std::pair(b.day, b.id) : std::pair(a.day, a.id) < std::pair(b.day, b.id);
        });
        std::vector<std::string> out;
        std::size_t moved = 0;
        for (const auto &w : todo) {
            const std::int64_t to = w.day + n;
            const std::string id = std::to_string(w.id);
            if (to < 0 || to > kMaxDay) {
                out.push_back("kept " + id + ": bad day");
                continue;
            }
            auto clash = std::find_if(at.begin(), at.end(), [&](const auto &kv) {
                return kv.first != w.id && kv.second.first == to && kv.second.second == w.title;
            });
            if (clash != at.end()) {
                out.push_back("kept " + id + ": clash with " + std::to_string(clash->first));
                continue;
            }
            client_.@@ll_workout_move(«token_, w.id, to»);
            at[w.id].first = to;
            moved++;
            out.push_back("moved " + id + " " + std::to_string(w.day) + " to " + std::to_string(to));
        }
        out.push_back(head + ": " + std::to_string(moved) + " moved, " + std::to_string(todo.size() - moved) + " kept");
        return out;
    }

    std::string tags(const std::string &key, const std::vector<std::string> &tags) {
        liftlog::Workout w;
        try {
            w = client_.@@ll_workout_find(«token_, me_, key»);
        } catch (const liftlog::NotFound &) {
            return key + ": no such workout";
        } catch (const liftlog::Invalid &) {
            return key + ": no such workout";
        }
        const std::set<std::string> want(tags.begin(), tags.end());
        if (want.size() > 8) return key + ": too many tags";
        const auto current = client_.@@ll_workout_tags(«token_, w.id»);
        const std::set<std::string> have(current.begin(), current.end());
        std::string changes;
        // Removing first keeps the workout under its limit of 8 tags.
        for (const auto &t : have) {
            if (want.contains(t)) continue;
            client_.@@ll_workout_untag(«token_, w.id, t»);
            changes += " -" + t;
        }
        for (const auto &t : want) {
            if (have.contains(t)) continue;
            client_.@@ll_workout_tag(«token_, w.id, t»);
            changes += " +" + t;
        }
        return key + ":" + (changes.empty() ? " unchanged" : changes);
    }

    std::string retag(const std::string &old, const std::string &tag) {
        // Read them all first: untagging shrinks the list under its cursors.
        std::vector<liftlog::Workout> tagged;
        std::string cursor;
        do {
            auto [page, next] = client_.@@ll_workouts_tagged(«token_, me_, old, cursor, 50»);
            tagged.insert(tagged.end(), page.begin(), page.end());
            cursor = next;
        } while (!cursor.empty());
        for (const auto &w : tagged) {
            client_.@@ll_workout_untag(«token_, w.id, old»);
            try {
                client_.@@ll_workout_tag(«token_, w.id, tag»);
            } catch (const liftlog::Conflict &) {
                continue;
            }
        }
        return "retag " + old + " " + tag + ": " + std::to_string(tagged.size()) + " workouts";
    }

  private:
    std::vector<liftlog::Workout> workouts(std::int64_t first, std::int64_t last) {
        std::vector<liftlog::Workout> items;
        std::string cursor;
        do {
            auto [page, next] = client_.@@ll_workouts_list(«token_, me_, first, last, cursor, 50»);
            items.insert(items.end(), page.begin(), page.end());
            cursor = next;
        } while (!cursor.empty());
        return items;
    }

    liftlog::Client &client_;
    std::string token_;
    std::int64_t me_;
};

static void run() {
    std::string line, word, handle, password;
    std::getline(std::cin, line);
    std::istringstream(line) >> word >> handle >> password;
    auto client = liftlog::connect();
    std::string token;
    try {
        token = client.@@ll_login(«handle, password»);
    } catch (const liftlog::Denied &) {
        std::cout << "login denied\n";
        return;
    }
    Editor ed(client, token, client.@@ll_whoami(«token»));
    std::ostringstream out;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (f.size() == 4 && f[0] == "shift") {
            for (const auto &x : ed.shift(std::stoll(f[1]), std::stoll(f[2]), std::stoll(f[3]))) out << x << "\n";
        } else if (f.size() >= 2 && f[0] == "tags") {
            out << ed.tags(f[1], std::vector<std::string>(f.begin() + 2, f.end())) << "\n";
        } else if (f.size() == 3 && f[0] == "retag") {
            out << ed.retag(f[1], f[2]) << "\n";
        }
    }
    std::cout << out.str();
}

int main() {
    try {
        run();
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
