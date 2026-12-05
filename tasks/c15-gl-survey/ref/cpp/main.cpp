#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "gridline.hpp"

namespace {

// The rect between two corners given in any order.
gridline::Rect rect(const std::vector<std::int64_t> &n) {
    return {std::min(n[0], n[2]), std::min(n[1], n[3]), std::llabs(n[2] - n[0]) + 1, std::llabs(n[3] - n[1]) + 1};
}

std::string corners(const gridline::Rect &r) {
    std::ostringstream s;
    s << r.x << " " << r.y << " " << r.x + r.w - 1 << " " << r.y + r.h - 1;
    return s.str();
}

std::string query(gridline::Client &client, const std::string &m, const std::string &layer, const std::string &cmd,
                  const std::vector<std::int64_t> &n) {
    std::ostringstream s;
    if (cmd == "at") {
        s << client.@@gl_get(«m, layer, gridline::Point{n[0], n[1]}»);
    } else if (cmd == "box") {
        auto r = rect(n);
        auto sum = client.@@gl_sum(«m, layer, r»);
        auto [lo, hi] = client.@@gl_extrema(«m, layer, r»);
        s << "sum " << sum << " min " << lo << " max " << hi;
    } else if (cmd == "where") {
        try {
            s << corners(client.@@gl_bounds(«m, layer, n[0]»));
        } catch (const gridline::NotFound &) {
            s << "none";
        }
    } else if (cmd == "region") {
        gridline::Point p{n[0], n[1]};
        auto size = client.@@gl_region_size(«m, layer, p»);
        s << size << " in " << corners(client.@@gl_region_bounds(«m, layer, p»));
    } else if (cmd == "sight") {
        try {
            auto hit = client.@@gl_first_hit(«m, layer, gridline::Point{n[0], n[1]}, gridline::Point{n[2], n[3]}, n[4]»);
            s << "blocked at " << hit.x << " " << hit.y;
        } catch (const gridline::NotFound &) {
            s << "clear";
        }
    } else if (cmd == "cost") {
        std::vector<gridline::Point> pts;
        for (std::size_t i = 0; i + 1 < n.size(); i += 2) pts.push_back({n[i], n[i + 1]});
        s << client.@@gl_path_cost(«m, layer, pts»);
    }
    return s.str();
}

void run() {
    std::string line, word, m, layer;
    std::getline(std::cin, line);
    std::istringstream head(line);
    head >> word >> m >> layer;
    auto client = gridline::connect();
    try {
        if (!client.@@gl_has_layer(«m, layer»)) {
            std::cout << "no layer\n";
            return;
        }
    } catch (const gridline::NotFound &) {
        std::cout << "no map\n";
        return;
    }
    std::ostringstream out;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string cmd;
        if (!(in >> cmd)) continue;
        std::vector<std::int64_t> n;
        for (std::int64_t v = 0; in >> v;) n.push_back(v);
        try {
            out << query(client, m, layer, cmd, n) << "\n";
        } catch (const gridline::OutOfBounds &) {
            out << "outside\n";
        }
    }
    std::cout << out.str();
}

}  // namespace

int main() {
    try {
        run();
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
