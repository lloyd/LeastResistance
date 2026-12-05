#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "cronicle.hpp"

using Words = std::vector<std::string>;

static constexpr std::int64_t PAGE = 20;

static Words series(cronicle::Client &client, const Words &f) {
    const std::string &res = f[1], &who = f[6];
    std::int64_t count = std::stoll(f[3]), length = std::stoll(f[5]);
    std::string rule = f[7];
    for (std::size_t i = 8; i < f.size(); i++) rule += " " + f[i];
    auto first = client.@@cr_parse_date(«f[2]»);
    auto minute = client.@@cr_parse_time(«f[4]»);
    auto dates = client.@@cr_occurrences(«rule, first, count»);
    Words out;
    std::size_t booked = 0;
    for (const auto &d : dates) {
        std::int64_t s = client.@@cr_stamp(«d, minute»);
        std::string note;
        try {
            note = "#" + std::to_string(client.@@cr_book(«res, s, s + length, who»));
            booked++;
        } catch (const cronicle::Blocked &) {
            note = "closed";
        } catch (const cronicle::Conflict &) {
            note = "taken";
        }
        out.push_back(client.@@cr_format_date(«d») + " " + note);
    }
    out.push_back("booked " + std::to_string(booked) + " of " + std::to_string(dates.size()));
    return out;
}

static Words clear(cronicle::Client &client, const Words &f) {
    const std::string &res = f[1], &who = f[2];
    auto from = client.@@cr_parse_date(«f[3]»);
    auto to = client.@@cr_parse_date(«f[4]»);
    std::int64_t at = client.@@cr_stamp(«from, 0»);
    std::int64_t till = client.@@cr_stamp(«to, 999») + 1;
    long n = 0;
    for (;;) {
        auto rows = client.@@cr_bookings(«res, at, till, PAGE»);
        for (const auto &bk : rows) {
            if (bk.who != who) continue;
            client.@@cr_cancel(«bk.id»);
            n++;
        }
        if (static_cast<std::int64_t>(rows.size()) < PAGE) break;
        at = rows.back().start + 1;
    }
    return {"cleared " + std::to_string(n)};
}

static void run() {
    auto client = cronicle::connect();
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        Words f;
        for (std::string w; in >> w;) f.push_back(w);
        Words lines;
        try {
            if (f.size() >= 8 && f[0] == "series") {
                lines = series(client, f);
            } else if (f.size() == 5 && f[0] == "clear") {
                lines = clear(client, f);
            }
        } catch (const cronicle::Invalid &) {
            lines = {"invalid"};
        } catch (const cronicle::NotFound &) {
            lines = {"missing"};
        }
        for (const auto &l : lines) out << l << "\n";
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
