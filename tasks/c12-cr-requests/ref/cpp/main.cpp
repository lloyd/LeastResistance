#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "cronicle.hpp"

using Words = std::vector<std::string>;

static std::int64_t start_of(cronicle::Client &client, const std::string &date, const std::string &time) {
    auto d = client.@@cr_parse_date(«date»);
    auto t = client.@@cr_parse_time(«time»);
    return client.@@cr_stamp(«d, t»);
}

static std::string book_or_bump(cronicle::Client &client, const Words &f) {
    const std::string &res = f[1], &who = f[5];
    std::int64_t length = std::stoll(f[4]);
    std::int64_t s = start_of(client, f[2], f[3]);
    try {
        return "#" + std::to_string(client.@@cr_book(«res, s, s + length, who»));
    } catch (const cronicle::Conflict &) {
        if (f[0] == "book") throw;
    }
    std::int64_t found = 0;
    try {
        found = client.@@cr_first_fit(«res, s, length»);
    } catch (const cronicle::NotFound &) {
        return "taken";
    }
    if (found / 1000 != s / 1000) return "taken";
    std::int64_t id = client.@@cr_book(«res, found, found + length, who»);
    return "#" + std::to_string(id) + " at " + client.@@cr_format_time(«found % 1000»);
}

static std::string request(cronicle::Client &client, const Words &f) {
    if (f[0] == "book" || f[0] == "bump") return book_or_bump(client, f);
    if (f[0] == "cancel") {
        client.@@cr_cancel(«std::stoll(f[1])»);
        return "cancelled #" + f[1];
    }
    if (f[0] == "move") {
        std::int64_t s = start_of(client, f[2], f[3]);
        client.@@cr_move(«std::stoll(f[1]), s»);
        return "moved #" + f[1];
    }
    if (f[0] == "shift") {
        auto bk = client.@@cr_booking(«std::stoll(f[1])»);
        auto day = client.@@cr_add_days(«client.@@cr_stamp_date(«bk.start»), std::stoll(f[2])»);
        client.@@cr_move(«bk.id, client.@@cr_stamp(«day, bk.start % 1000»)»);
        return "moved #" + std::to_string(bk.id) + " to " + client.@@cr_format_date(«day»);
    }
    if (f[0] == "show") {
        auto bk = client.@@cr_booking(«std::stoll(f[1])»);
        std::int64_t base = bk.start - bk.start % 1000;
        auto date = client.@@cr_format_date(«client.@@cr_stamp_date(«bk.start»)»);
        auto start = client.@@cr_format_time(«bk.start - base»);
        auto stop = client.@@cr_format_time(«bk.stop - base»);
        return "#" + std::to_string(bk.id) + " " + bk.resource + " " + date + " " + start + "-" + stop + " " + bk.who;
    }
    return "";
}

static void run() {
    auto client = cronicle::connect();
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        Words f;
        for (std::string w; in >> w;) f.push_back(w);
        if (f.empty()) continue;
        std::string text;
        try {
            text = request(client, f);
        } catch (const cronicle::Invalid &) {
            text = "invalid";
        } catch (const cronicle::NotFound &) {
            text = "missing";
        } catch (const cronicle::Blocked &) {
            text = "blocked";
        } catch (const cronicle::Conflict &) {
            text = "taken";
        }
        if (!text.empty()) out << text << "\n";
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
