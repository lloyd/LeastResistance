#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "gridline.hpp"

namespace {

constexpr int kTries = 3;

using Line = std::vector<std::string>;

std::string word(const gridline::Error &e) {
    if (dynamic_cast<const gridline::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const gridline::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const gridline::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const gridline::OutOfBounds *>(&e)) return "outside";
    if (dynamic_cast<const gridline::Busy *>(&e)) return "busy";
    if (dynamic_cast<const gridline::Locked *>(&e)) return "locked";
    if (dynamic_cast<const gridline::Unreachable *>(&e)) return "unreachable";
    return "full";
}

gridline::Rect rect(const std::vector<std::int64_t> &n) {
    return {std::min(n[0], n[2]), std::min(n[1], n[3]), std::llabs(n[2] - n[0]) + 1, std::llabs(n[3] - n[1]) + 1};
}

// One batch command as one write call; how many cells it changed.
std::int64_t apply(gridline::Client &c, const std::string &m, const std::string &layer, const Line &f) {
    std::vector<std::int64_t> n;
    for (std::size_t i = 1; i < f.size(); i++) n.push_back(std::stoll(f[i]));
    if (f[0] == "set") return c.@@gl_set(«m, layer, gridline::Point{n[0], n[1]}, n[2]») != n[2] ? 1 : 0;
    if (f[0] == "fill") return c.@@gl_fill_rect(«m, layer, rect(n), n[4]»);
    if (f[0] == "flood") return c.@@gl_flood(«m, layer, gridline::Point{n[0], n[1]}, n[2]»);
    if (f[0] == "recolor") return c.@@gl_replace(«m, layer, rect(n), n[4], n[5]»);
    if (f[0] == "bump") return c.@@gl_shift(«m, layer, rect(n), n[4]»);
    if (f[0] == "paste") return c.@@gl_copy_rect(«m, layer, rect(n), layer, gridline::Point{n[4], n[5]}»);
    std::vector<gridline::Point> pts;
    for (std::size_t i = 0; i + 1 < n.size(); i += 2) pts.push_back({n[i], n[i + 1]});
    return c.@@gl_fill_line(«m, layer, pts, n.back()»);
}

// Applies every command or none; the line to print.
std::string run_batch(gridline::Client &c, const std::string &m, const std::string &layer,
                      const std::vector<Line> &body) {
    const std::string scratch = layer + "_undo";
    try {
        c.@@gl_clone_layer(«m, layer, scratch»);
    } catch (const gridline::NotFound &) {
        return "no layer";
    }
    std::int64_t total = 0;
    for (std::size_t k = 0; k < body.size(); k++) {
        for (int t = 1;; t++) {
            try {
                total += apply(c, m, layer, body[k]);
                break;
            } catch (const gridline::Error &e) {
                if (dynamic_cast<const gridline::Busy *>(&e) && t < kTries) continue;
                c.@@gl_drop_layer(«m, layer»);
                c.@@gl_rename_layer(«m, scratch, layer»);
                return "undone at " + std::to_string(k + 1) + " " + word(e);
            }
        }
    }
    c.@@gl_drop_layer(«m, scratch»);
    return "done " + std::to_string(total);
}

void run() {
    std::vector<Line> lines;
    for (std::string text; std::getline(std::cin, text);) {
        std::istringstream in(text);
        Line f;
        for (std::string w; in >> w;) f.push_back(w);
        if (!f.empty()) lines.push_back(f);
    }
    const std::string m = lines[0][1];
    auto c = gridline::connect();
    gridline::Rect extent;
    try {
        extent = c.@@gl_extent(«m»);
    } catch (const gridline::NotFound &) {
        std::cout << "no map\n";
        return;
    }
    std::ostringstream out;
    for (std::size_t i = 1; i < lines.size();) {
        std::size_t j = i + 1;
        while (lines[j][0] != "end") j++;
        out << run_batch(c, m, lines[i][1], std::vector<Line>(lines.begin() + static_cast<long>(i) + 1, lines.begin() + static_cast<long>(j))) << "\n";
        i = j + 1;
    }
    for (const auto &layer : c.@@gl_layers(«m»)) out << layer << " " << c.@@gl_sum(«m, layer, extent») << "\n";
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
