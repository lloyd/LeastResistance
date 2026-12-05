#include <algorithm>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "liftlog.hpp"

static int rank(const std::string &role) {
    if (role == "owner") return 0;
    if (role == "admin") return 1;
    return 2;
}

static void roster(liftlog::Client &client, const std::string &token, const std::string &name, std::ostream &out) {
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
    std::vector<std::tuple<int, std::string, std::string, std::int64_t>> rows;
    std::string cursor;
    do {
        auto [members, next] = client.@@ll_club_members(«token, club.id, cursor, 50»);
        std::vector<std::int64_t> ids;
        for (const auto &m : members) ids.push_back(m.athlete);
        std::map<std::int64_t, std::string> handles;
        for (const auto &a : client.@@ll_athletes_get_many(«token, ids»)) handles[a.id] = a.handle;
        for (const auto &m : members) rows.emplace_back(rank(m.role), handles[m.athlete], m.role, m.since);
        cursor = next;
    } while (!cursor.empty());
    std::sort(rows.begin(), rows.end());
    out << name << ": " << rows.size() << "\n";
    for (const auto &[r, handle, role, since] : rows) out << role << " " << handle << " " << since << "\n";
}

static void run() {
    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);)
        if (line.find_first_not_of(" \t\r") != std::string::npos) lines.push_back(line);
    std::istringstream head(lines.at(0));
    std::string word, handle, password;
    head >> word >> handle >> password;
    auto client = liftlog::connect();
    std::ostringstream out;
    std::string token;
    try {
        token = client.@@ll_login(«handle, password»);
    } catch (const liftlog::Denied &) {
        std::cout << "login denied\n";
        return;
    }
    for (std::size_t i = 1; i < lines.size(); i++) {
        std::istringstream in(lines[i]);
        std::string cmd, name, extra;
        in >> cmd >> name >> extra;
        if (cmd == "club" && !name.empty() && extra.empty()) roster(client, token, name, out);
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
