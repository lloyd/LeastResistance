#include <iostream>
#include <sstream>
#include <string>
#include <typeinfo>
#include <vector>

#include "quant.hpp"

static constexpr int kAttempts = 3;

static std::string kind(const quant::Error &e) {
    if (dynamic_cast<const quant::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const quant::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const quant::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const quant::Denied *>(&e)) return "denied";
    if (dynamic_cast<const quant::Busy *>(&e)) return "busy";
    if (dynamic_cast<const quant::Mismatch *>(&e)) return "mismatch";
    if (dynamic_cast<const quant::Inexact *>(&e)) return "inexact";
    if (dynamic_cast<const quant::Insufficient *>(&e)) return "insufficient";
    if (dynamic_cast<const quant::Overflow *>(&e)) return "overflow";
    if (dynamic_cast<const quant::Full *>(&e)) return "full";
    throw std::bad_cast();
}

static std::string archive(quant::Client &client, const std::string &series, const std::string &unit,
                           const std::string &reg) {
    auto q = client.@@qu_load(«reg»);
    auto v = client.@@qu_convert(«q, unit, "nearest"»);
    auto index = client.@@qu_record(«series, v»);
    for (int attempt = 1;; attempt++) {
        try {
            client.@@qu_clear(«reg»);
            return reg + ": archived as " + series + "[" + std::to_string(index) + "] = " + std::to_string(v.amount) +
                   " " + v.unit;
        } catch (const quant::Busy &) {
            if (attempt < kAttempts) continue;
            client.@@qu_truncate(«series, index»);
            throw;
        } catch (const quant::Error &) {
            client.@@qu_truncate(«series, index»);
            throw;
        }
    }
}

static std::vector<std::string> matching(quant::Client &client, const std::string &prefix) {
    std::vector<std::string> names;
    std::string after;
    for (;;) {
        auto page = client.@@qu_registers(«prefix, after, 100»);
        names.insert(names.end(), page.begin(), page.end());
        if (page.size() < 100) return names;
        after = page.back();
    }
}

static void run() {
    std::string head, word, series, unit;
    std::getline(std::cin, head);
    std::istringstream(head) >> word >> series >> unit;
    auto client = quant::connect();
    try {
        client.@@qu_dimension_of(«unit»);
    } catch (const quant::Error &e) {
        std::cout << unit << ": " << kind(e) << "\n";
        return;
    }
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::vector<std::string> names{line};
        if (!line.empty() && line.back() == '*') {
            names = matching(client, line.substr(0, line.size() - 1));
            if (names.empty()) out << line << ": none\n";
        }
        for (const auto &reg : names) {
            try {
                out << archive(client, series, unit, reg) << "\n";
            } catch (const quant::Error &e) {
                out << reg << ": " << kind(e) << "\n";
            }
        }
    }
    std::int64_t n = 0;
    try {
        n = client.@@qu_series_length(«series»);
    } catch (const quant::NotFound &) {
        n = 0;
    }
    out << series << ": " << n << " readings\n";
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
