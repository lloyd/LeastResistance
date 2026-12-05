#include <algorithm>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "quant.hpp"

static void run() {
    auto client = quant::connect();
    std::map<std::string, std::string> dim_of;
    std::map<std::string, std::pair<std::int64_t, std::int64_t>> factor;
    std::map<std::string, std::vector<std::string>> ranked;
    std::ostringstream out;

    for (std::string line; std::getline(std::cin, line);) {
        quant::Quantity q;
        try {
            q = client.@@qu_parse(«line»);
        } catch (const quant::Invalid &) {
            out << "invalid\n";
            continue;
        } catch (const quant::NotFound &) {
            out << "unknown\n";
            continue;
        }
        if (!dim_of.count(q.unit)) dim_of[q.unit] = client.@@qu_dimension_of(«q.unit»);
        const std::string d = dim_of[q.unit];
        if (!ranked.count(d)) {
            auto names = client.@@qu_units(«d»);
            for (const auto &n : names)
                if (!factor.count(n)) factor[n] = client.@@qu_factor(«n»);
            std::sort(names.begin(), names.end(), [&](const std::string &a, const std::string &b) {
                auto [an, ad] = factor[a];
                auto [bn, bd] = factor[b];
                if (an * bd != bn * ad) return an * bd > bn * ad;
                return a < b;
            });
            ranked[d] = names;
        }
        for (const auto &cand : ranked[d]) {
            quant::Quantity r;
            try {
                r = client.@@qu_convert(«q, cand, "exact"»);
            } catch (const quant::Inexact &) {
                continue;
            }
            out << r.amount << " " << r.unit << "\n";
            break;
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
