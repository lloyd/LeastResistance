#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "cronicle.hpp"

static std::string answer(cronicle::Client &client, const std::string &res, const std::string &text, std::int64_t length) {
    cronicle::Date date;
    try {
        date = client.@@cr_parse_date(«text»);
    } catch (const cronicle::Invalid &) {
        return "bad date";
    }
    std::vector<std::pair<std::int64_t, std::int64_t>> windows;
    try {
        windows = client.@@cr_free_windows(«res, date»);
    } catch (const cronicle::NotFound &) {
        return "no such resource";
    } catch (const cronicle::Invalid &) {
        return "no such resource";
    } catch (const cronicle::Blocked &) {
        try {
            return "closed: " + client.@@cr_holiday(«date»);
        } catch (const cronicle::NotFound &) {
            return "closed: rest";
        }
    }
    std::string spans;
    for (const auto &[a, b] : windows) {
        if (b - a < length) continue;
        std::int64_t base = a - a % 1000;
        spans += (spans.empty() ? "free: " : " ") + client.@@cr_format_time(«a - base»);
        spans += "-" + client.@@cr_format_time(«b - base»);
    }
    if (!spans.empty()) return spans;
    auto next = client.@@cr_add_days(«date, 1»);
    std::int64_t start = client.@@cr_stamp(«next, 0»);
    try {
        std::int64_t found = client.@@cr_first_fit(«res, start, length»);
        return "full; next: " + client.@@cr_format_stamp(«found»);
    } catch (const cronicle::NotFound &) {
        return "full; next: none";
    }
}

static void run() {
    auto client = cronicle::connect();
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (f.size() == 3) out << answer(client, f[0], f[1], std::stoll(f[2])) << "\n";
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
