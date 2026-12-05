#include <algorithm>
#include <cstdio>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "liftlog.hpp"

static std::string kg(std::int64_t grams) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%lld.%03lld", static_cast<long long>(grams / 1000), static_cast<long long>(grams % 1000));
    return buf;
}

template <class T>
static std::vector<std::vector<T>> chunks(const std::vector<T> &xs, std::size_t n) {
    std::vector<std::vector<T>> out;
    for (std::size_t i = 0; i < xs.size(); i += n)
        out.emplace_back(xs.begin() + static_cast<std::ptrdiff_t>(i), xs.begin() + static_cast<std::ptrdiff_t>(std::min(i + n, xs.size())));
    return out;
}

struct Stats {
    std::int64_t workouts = 0, sets = 0, volume = 0;
    std::optional<liftlog::Set> top;
};

static void digest(liftlog::Client &client, const std::string &token, std::int64_t day, std::ostream &out) {
    std::vector<liftlog::Workout> workouts;
    std::string cursor;
    for (;;) {
        auto [page, next] = client.@@ll_feed(«token, cursor, 50»);
        for (const auto &w : page)
            if (w.day >= day) workouts.push_back(w);
        // The feed runs latest first, so nothing after this page is recent enough.
        if (next.empty() || page.back().day < day) break;
        cursor = next;
    }
    std::map<std::int64_t, Stats> all;
    std::map<std::int64_t, std::int64_t> owner;
    std::vector<std::int64_t> busy;
    for (const auto &w : workouts) {
        owner[w.id] = w.athlete;
        all[w.athlete].workouts++;
        if (w.sets > 0) busy.push_back(w.id);
    }
    std::set<std::int64_t> exercise_set;
    for (const auto &ids : chunks(busy, 20)) {
        for (const auto &s : client.@@ll_sets_for_workouts(«token, ids»)) {
            exercise_set.insert(s.exercise);
            Stats &st = all[owner[s.workout]];
            st.sets++;
            st.volume += s.grams * s.reps;
            if (!st.top || std::make_tuple(s.grams, s.reps, -s.id) > std::make_tuple(st.top->grams, st.top->reps, -st.top->id))
                st.top = s;
        }
    }
    std::vector<std::int64_t> athletes;
    for (const auto &[a, st] : all) athletes.push_back(a);
    std::map<std::int64_t, std::string> handles, names;
    for (const auto &ids : chunks(athletes, 50))
        for (const auto &a : client.@@ll_athletes_get_many(«token, ids»)) handles[a.id] = a.handle;
    const std::vector<std::int64_t> exercise_ids(exercise_set.begin(), exercise_set.end());
    for (const auto &ids : chunks(exercise_ids, 50))
        for (const auto &e : client.@@ll_exercises_get_many(«token, ids»)) names[e.id] = e.name;
    std::sort(athletes.begin(), athletes.end(), [&](std::int64_t a, std::int64_t b) {
        if (all[a].volume != all[b].volume) return all[a].volume > all[b].volume;
        return handles[a] < handles[b];
    });
    out << "digest " << day << ": " << workouts.size() << " workouts from " << athletes.size() << " athletes\n";
    for (auto a : athletes) {
        const Stats &st = all[a];
        out << handles[a] << " " << st.workouts << " workouts, " << st.sets << " sets, " << kg(st.volume) << " kg";
        if (st.top) out << ", best " << names[st.top->exercise] << " " << kg(st.top->grams) << " x " << st.top->reps;
        out << "\n";
    }
}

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
    std::ostringstream out;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::int64_t day = 0;
        if (in >> word >> day && word == "digest") digest(client, token, day, out);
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
