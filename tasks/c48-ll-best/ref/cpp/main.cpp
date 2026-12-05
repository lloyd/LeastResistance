#include <algorithm>
#include <cstdio>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "liftlog.hpp"

static std::string kg(std::int64_t grams) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%lld.%03lld", static_cast<long long>(grams / 1000), static_cast<long long>(grams % 1000));
    return buf;
}

// Splits ids into consecutive runs of at most n.
static std::vector<std::vector<std::int64_t>> chunks(const std::vector<std::int64_t> &ids, std::size_t n) {
    std::vector<std::vector<std::int64_t>> out;
    for (std::size_t i = 0; i < ids.size(); i += n)
        out.emplace_back(ids.begin() + static_cast<std::ptrdiff_t>(i), ids.begin() + static_cast<std::ptrdiff_t>(std::min(i + n, ids.size())));
    return out;
}

struct Top {
    std::int64_t grams = -1, reps = 0, n = 0;
};

static void best(liftlog::Client &client, const std::string &token, const std::string &handle, std::int64_t first,
                 std::int64_t last, std::ostream &out) {
    const std::string head = handle + " " + std::to_string(first) + "-" + std::to_string(last) + ":";
    liftlog::Athlete athlete;
    try {
        athlete = client.@@ll_athlete_find(«token, handle»);
    } catch (const liftlog::NotFound &) {
        out << head << " unknown\n";
        return;
    } catch (const liftlog::Invalid &) {
        out << head << " unknown\n";
        return;
    }
    std::vector<liftlog::Workout> workouts;
    try {
        std::string cursor;
        do {
            auto [page, next] = client.@@ll_workouts_list(«token, athlete.id, first, last, cursor, 50»);
            workouts.insert(workouts.end(), page.begin(), page.end());
            cursor = next;
        } while (!cursor.empty());
    } catch (const liftlog::Invalid &) {
        out << head << " bad range\n";
        return;
    } catch (const liftlog::Denied &) {
        out << head << " private\n";
        return;
    }
    std::vector<std::int64_t> busy;
    for (const auto &w : workouts)
        if (w.sets > 0) busy.push_back(w.id);
    std::vector<liftlog::Set> sets;
    for (const auto &ids : chunks(busy, 20)) {
        auto got = client.@@ll_sets_for_workouts(«token, ids»);
        sets.insert(sets.end(), got.begin(), got.end());
    }
    std::set<std::int64_t> distinct;
    for (const auto &s : sets) distinct.insert(s.exercise);
    std::map<std::int64_t, std::string> names;
    for (const auto &ids : chunks(std::vector<std::int64_t>(distinct.begin(), distinct.end()), 50))
        for (const auto &e : client.@@ll_exercises_get_many(«token, ids»)) names[e.id] = e.name;
    std::map<std::string, Top> tops;
    std::int64_t volume = 0;
    for (const auto &s : sets) {
        Top &t = tops[names[s.exercise]];
        if (s.grams > t.grams || (s.grams == t.grams && s.reps > t.reps)) {
            t.grams = s.grams;
            t.reps = s.reps;
        }
        t.n++;
        volume += s.grams * s.reps;
    }
    out << head << " " << workouts.size() << " workouts, " << sets.size() << " sets, " << kg(volume) << " kg\n";
    for (const auto &[name, t] : tops) out << "- " << name << " " << kg(t.grams) << " x " << t.reps << ", " << t.n << " sets\n";
}

static void run() {
    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);)
        if (line.find_first_not_of(" \t\r") != std::string::npos) lines.push_back(line);
    std::istringstream head(lines.at(0));
    std::string word, handle, password;
    head >> word >> handle >> password;
    auto client = liftlog::connect();
    std::string token;
    try {
        token = client.@@ll_login(«handle, password»);
    } catch (const liftlog::Denied &) {
        std::cout << "login denied\n";
        return;
    }
    std::ostringstream out;
    for (std::size_t i = 1; i < lines.size(); i++) {
        std::istringstream in(lines[i]);
        std::string cmd, who;
        std::int64_t first = 0, last = 0;
        if (in >> cmd >> who >> first >> last && cmd == "best") best(client, token, who, first, last, out);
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
