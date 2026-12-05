#include <algorithm>
#include <cstdio>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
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

// Every item of a paged list; fetch takes a cursor.
template <class F>
static auto read_all(F fetch) {
    decltype(fetch(std::string()).first) items;
    std::string cursor;
    do {
        auto [page, next] = fetch(cursor);
        items.insert(items.end(), page.begin(), page.end());
        cursor = next;
    } while (!cursor.empty());
    return items;
}

static void cheer(liftlog::Client &client, const std::string &token, std::int64_t me, std::set<std::int64_t> &cheered,
                  const std::string &name, std::int64_t day, std::ostream &out) {
    liftlog::Club club;
    try {
        club = client.@@ll_club_find(«token, name»);
    } catch (const liftlog::NotFound &) {
        out << name << ": no such club\n";
        return;
    } catch (const liftlog::Invalid &) {
        out << name << ": no such club\n";
        return;
    }
    auto members = read_all([&](const std::string &cursor) { return client.@@ll_club_members(«token, club.id, cursor, 50»); });
    std::vector<std::int64_t> others;
    for (const auto &m : members)
        if (m.athlete != me) others.push_back(m.athlete);
    if (others.size() == members.size()) {
        out << name << ": not a member\n";
        return;
    }
    std::map<std::int64_t, std::string> handles;
    for (const auto &ids : chunks(others, 50))
        for (const auto &a : client.@@ll_athletes_get_many(«token, ids»)) handles[a.id] = a.handle;
    std::vector<std::pair<std::int64_t, std::optional<std::vector<liftlog::Record>>>> todo;
    std::set<std::int64_t> wanted;
    for (std::int64_t athlete : others) {
        try {
            auto records = read_all([&](const std::string &cursor) { return client.@@ll_records_since(«token, athlete, day, cursor, 50»); });
            std::vector<liftlog::Record> fresh;
            for (const auto &r : records) {
                if (cheered.count(r.id)) continue;
                fresh.push_back(r);
                wanted.insert(r.exercise);
            }
            todo.emplace_back(athlete, fresh);
        } catch (const liftlog::Denied &) {
            todo.emplace_back(athlete, std::nullopt);
        }
    }
    std::map<std::int64_t, std::string> names;
    for (const auto &ids : chunks(std::vector<std::int64_t>(wanted.begin(), wanted.end()), 50))
        for (const auto &e : client.@@ll_exercises_get_many(«token, ids»)) names[e.id] = e.name;
    int posted = 0;
    for (const auto &[athlete, records] : todo) {
        const std::string &handle = handles[athlete];
        if (!records) {
            out << handle << " private\n";
            continue;
        }
        for (const auto &r : *records) {
            const std::string &exercise = names[r.exercise];
            const std::string text = "Nice " + exercise + ": " + kg(r.grams) + " kg x " + std::to_string(r.reps);
            client.@@ll_comment_post(«token, "record", r.id, text»);
            cheered.insert(r.id);
            posted++;
            out << handle << " " << exercise << " " << kg(r.grams) << " x " << r.reps << "\n";
        }
    }
    out << name << ": " << posted << " new\n";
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
    const std::int64_t me = client.@@ll_whoami(«token»);
    std::set<std::int64_t> cheered;
    for (const auto &k : read_all([&](const std::string &cursor) { return client.@@ll_comments_by(«token, me, cursor, 50»); }))
        if (k.kind == "record") cheered.insert(k.target);
    std::ostringstream out;
    for (std::size_t i = 1; i < lines.size(); i++) {
        std::istringstream in(lines[i]);
        std::string cmd, name;
        std::int64_t day = 0;
        if (in >> cmd >> name >> day && cmd == "cheer") cheer(client, token, me, cheered, name, day, out);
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
