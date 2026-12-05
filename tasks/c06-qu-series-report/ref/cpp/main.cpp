#include <iostream>
#include <sstream>
#include <string>
#include <typeinfo>
#include <vector>

#include "quant.hpp"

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

static std::string report(quant::Client &client, const std::string &name, const std::string &unit,
                          const std::string &mode) {
    std::vector<quant::Quantity> readings;
    for (;;) {
        auto page = client.@@qu_readings(«name, static_cast<std::int64_t>(readings.size()), 100»);
        readings.insert(readings.end(), page.begin(), page.end());
        if (page.size() < 100) break;
    }
    if (readings.empty()) return name + ": n=0";
    auto total = client.@@qu_convert(«readings[0], unit, mode»);
    quant::Quantity lo = readings[0], hi = readings[0];
    for (std::size_t i = 1; i < readings.size(); i++) {
        const auto &r = readings[i];
        auto v = client.@@qu_convert(«r, unit, mode»);
        total = client.@@qu_add(«total, v»);
        if (client.@@qu_compare(«r, lo») < 0) lo = r;
        else if (client.@@qu_compare(«r, hi») > 0) hi = r;
    }
    std::ostringstream s;
    s << name << ": n=" << readings.size() << " sum=" << total.amount << " " << total.unit << " min=" << lo.amount
      << " " << lo.unit << " max=" << hi.amount << " " << hi.unit;
    return s.str();
}

static void run() {
    auto client = quant::connect();
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string name, unit, mode;
        in >> name >> unit >> mode;
        try {
            out << report(client, name, unit, mode) << "\n";
        } catch (const quant::Error &e) {
            out << name << ": " << kind(e) << "\n";
        }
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
