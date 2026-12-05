#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "cronicle.hpp"

static constexpr std::int64_t kPage = 20;

static void agenda(cronicle::Client &client, const std::string &res, const std::string &a, const std::string &b,
                   std::ostream &out) {
    cronicle::Date first, last;
    try {
        first = client.@@cr_parse_date(«a»);
        last = client.@@cr_parse_date(«b»);
    } catch (const cronicle::Invalid &) {
        out << "bad date\n";
        return;
    }
    std::int64_t since = client.@@cr_stamp(«first, 0»);
    std::int64_t till = client.@@cr_stamp(«last, 999») + 1;
    if (till < since) {
        out << "bad range\n";
        return;
    }
    std::vector<cronicle::Booking> rows;
    try {
        for (std::int64_t at = since;;) {
            auto page = client.@@cr_bookings(«res, at, till, kPage»);
            rows.insert(rows.end(), page.begin(), page.end());
            if (static_cast<std::int64_t>(page.size()) < kPage) break;
            at = page.back().start + 1;
        }
    } catch (const cronicle::NotFound &) {
        out << "no such resource\n";
        return;
    } catch (const cronicle::Invalid &) {
        out << "no such resource\n";
        return;
    }
    for (const auto &bk : rows) {
        auto day = client.@@cr_stamp_date(«bk.start»);
        std::int64_t base = bk.start - bk.start % 1000;
        std::string weekday;
        try {
            weekday = "w" + std::to_string(client.@@cr_weekday(«day»));
        } catch (const cronicle::Outside &) {
            weekday = "fold";
        }
        auto start = client.@@cr_format_time(«bk.start - base»);
        auto stop = client.@@cr_format_time(«bk.stop - base»);
        out << client.@@cr_format_date(«day») << " " << weekday << " " << start << "-" << stop << " " << bk.who << " #"
            << bk.id << "\n";
    }
    out << "total " << rows.size() << "\n";
}

static void run() {
    auto client = cronicle::connect();
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (f.size() == 3) agenda(client, f[0], f[1], f[2], out);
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
