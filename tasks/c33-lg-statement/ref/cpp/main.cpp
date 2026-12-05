#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

#include "ledger.hpp"

static std::string money(std::int64_t v, std::int64_t scale) {
    if (scale == 0) return std::to_string(v);
    std::int64_t unit = 1;
    for (std::int64_t i = 0; i < scale; i++) unit *= 10;
    std::int64_t a = v < 0 ? -v : v;
    std::ostringstream s;
    s << (v < 0 ? "-" : "") << a / unit << '.' << std::setw(static_cast<int>(scale)) << std::setfill('0') << a % unit;
    return s.str();
}

static void run() {
    auto client = ledger::connect();
    std::map<std::string, std::int64_t> scales;
    std::map<std::int64_t, std::string> dates;
    std::ostringstream out;
    std::string name;
    while (std::cin >> name) {
        std::string code;
        try {
            code = client.@@lg_account_currency(«name»);
        } catch (const ledger::Invalid &) {
            out << name << ": invalid\n";
            continue;
        } catch (const ledger::NotFound &) {
            out << name << ": not found\n";
            continue;
        }
        auto it = scales.find(code);
        if (it == scales.end()) it = scales.emplace(code, client.@@lg_currency_scale(«code»)).first;
        const std::int64_t scale = it->second;
        out << name << " " << code << "\n";
        std::int64_t after = 0, total = 0, n = 0;
        for (;;) {
            auto page = client.@@lg_register(«name, after, 100»);
            for (const auto &[seq, amount] : page) {
                if (!dates.count(seq)) {
                    auto d = client.@@lg_entry_date(«seq»);
                    std::ostringstream s;
                    s << std::setfill('0') << std::setw(4) << d / 10000 << '-' << std::setw(2) << d / 100 % 100 << '-' << std::setw(2)
                      << d % 100;
                    dates[seq] = s.str();
                }
                total += amount;
                n++;
                out << seq << " " << dates[seq] << " " << money(amount, scale) << " " << money(total, scale) << "\n";
            }
            if (page.size() < 100) break;
            after = page.back().first;
        }
        out << "lines " << n << " balance " << money(total, scale) << "\n";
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
