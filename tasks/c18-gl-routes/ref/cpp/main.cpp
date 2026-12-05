#include <cstdint>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "gridline.hpp"

namespace {

struct Session {
    gridline::Client client;
    std::string m, layer, trail;
    std::int64_t wall;
    std::optional<gridline::Rect> extent;

    std::string command(const std::vector<std::string> &f) {
        std::vector<std::int64_t> n;
        for (std::size_t i = 1; i < f.size(); i++) n.push_back(std::stoll(f[i]));
        std::ostringstream s;
        if (f[0] == "trail") {
            if (!extent) extent = client.@@gl_extent(«m»);
            s << "trail " << extent->w * extent->h - client.@@gl_count(«m, trail, *extent, 0»);
            return s.str();
        }
        gridline::Point a{n[0], n[1]}, b{n[2], n[3]};
        if (f[0] == "dist") {
            std::vector<std::int64_t> d;
            for (const char *k : {"manhattan", "chebyshev", "euclid2"}) d.push_back(client.@@gl_distance(«a, b, k»));
            s << "manhattan " << d[0] << " chebyshev " << d[1] << " euclid2 " << d[2];
        } else if (f[0] == "steps") {
            s << client.@@gl_steps(«m, layer, a, b, wall»);
        } else if (f[0] == "look") {
            try {
                auto p = client.@@gl_first_hit(«m, layer, a, b, wall»);
                s << "hit " << p.x << " " << p.y;
            } catch (const gridline::NotFound &) {
                s << "clear";
            }
        } else if (f[0] == "walk") {
            auto route = client.@@gl_route(«m, layer, a, b, wall»);
            s << "steps " << route.size() - 1 << " cost " << client.@@gl_path_cost(«m, layer, route»);
            try {
                auto k = client.@@gl_fill_line(«m, trail, route, n[4]»);
                s << " marked " << k;
            } catch (const gridline::Locked &) {
                s << " locked";
            }
        }
        return s.str();
    }
};

void run() {
    std::string line, word, m, layer, trail;
    std::int64_t wall = 0;
    std::getline(std::cin, line);
    std::istringstream head(line);
    head >> word >> m >> layer >> wall >> trail;
    Session s{gridline::connect(), m, layer, trail, wall, std::nullopt};
    std::ostringstream out;
    try {
        if (!s.client.@@gl_has_layer(«m, layer»)) {
            std::cout << "no layer\n";
            return;
        }
        if (!s.client.@@gl_has_layer(«m, trail»)) {
            s.client.@@gl_add_layer(«m, trail, 0»);
            out << "new trail\n";
        }
    } catch (const gridline::NotFound &) {
        std::cout << "no map\n";
        return;
    }
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (f.empty()) continue;
        try {
            out << s.command(f) << "\n";
        } catch (const gridline::OutOfBounds &) {
            out << "outside\n";
        } catch (const gridline::Unreachable &) {
            out << "unreachable\n";
        } catch (const gridline::Invalid &) {
            out << "invalid\n";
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
