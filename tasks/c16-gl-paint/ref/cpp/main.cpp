#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "gridline.hpp"

namespace {

std::vector<gridline::Point> points(const std::vector<std::int64_t> &n, std::size_t count) {
    std::vector<gridline::Point> pts;
    for (std::size_t i = 0; i + 1 < count; i += 2) pts.push_back({n[i], n[i + 1]});
    return pts;
}

void run() {
    std::string line, word, m, layer;
    std::int64_t w = 0, h = 0;
    std::getline(std::cin, line);
    std::istringstream head(line);
    head >> word >> m >> layer >> w >> h;
    auto client = gridline::connect();
    std::ostringstream out;

    bool has = false;
    try {
        has = client.@@gl_has_layer(«m, layer»);
    } catch (const gridline::NotFound &) {
        client.@@gl_create_map(«m, w, h»);
        out << "new map\n";
    }
    if (!has) {
        client.@@gl_add_layer(«m, layer, 0»);
        out << "new layer\n";
    }

    std::optional<gridline::Rect> extent;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string cmd;
        if (!(in >> cmd)) continue;
        std::vector<std::int64_t> n;
        for (std::int64_t v = 0; in >> v;) n.push_back(v);
        // Each line is built apart so that a failing call leaves no partial text.
        std::ostringstream s;
        try {
            if (cmd == "dot") {
                s << "was " << client.@@gl_set(«m, layer, gridline::Point{n[0], n[1]}, n[2]») << "\n";
            } else if (cmd == "rect") {
                gridline::Rect r{std::min(n[0], n[2]), std::min(n[1], n[3]), std::llabs(n[2] - n[0]) + 1,
                                 std::llabs(n[3] - n[1]) + 1};
                s << "changed " << client.@@gl_fill_rect(«m, layer, r, n[4]») << "\n";
            } else if (cmd == "frame") {
                auto pts = points({n[0], n[1], n[2], n[1], n[2], n[3], n[0], n[3], n[0], n[1]}, 10);
                s << "changed " << client.@@gl_fill_line(«m, layer, pts, n[4]») << "\n";
            } else if (cmd == "line") {
                s << "changed " << client.@@gl_fill_line(«m, layer, points(n, n.size() - 1), n.back()») << "\n";
            } else if (cmd == "flood") {
                s << "changed " << client.@@gl_flood(«m, layer, gridline::Point{n[0], n[1]}, n[2]») << "\n";
            } else if (cmd == "swap" || cmd == "show") {
                if (!extent) extent = client.@@gl_extent(«m»);
                const auto r = *extent;
                auto cells = client.@@gl_read_rect(«m, layer, r»);
                if (cmd == "show") {
                    for (std::size_t i = 0; i < cells.size(); i++)
                        s << cells[i] << ((i + 1) % static_cast<std::size_t>(r.w) == 0 ? "\n" : " ");
                } else {
                    for (auto &v : cells) v = v == n[0] ? n[1] : v == n[1] ? n[0] : v;
                    s << "changed " << client.@@gl_write_rect(«m, layer, r, cells») << "\n";
                }
            }
        } catch (const gridline::OutOfBounds &) {
            out << "outside\n";
            continue;
        } catch (const gridline::Locked &) {
            out << "locked\n";
            continue;
        } catch (const gridline::Invalid &) {
            out << "invalid\n";
            continue;
        }
        out << s.str();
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
