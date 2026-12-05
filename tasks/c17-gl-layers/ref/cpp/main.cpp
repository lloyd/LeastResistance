#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "gridline.hpp"

namespace {

gridline::Rect rect(std::int64_t x0, std::int64_t y0, std::int64_t x1, std::int64_t y1) {
    return {std::min(x0, x1), std::min(y0, y1), std::llabs(x1 - x0) + 1, std::llabs(y1 - y0) + 1};
}

std::int64_t num(const std::string &s) { return std::stoll(s); }

// A new layer target: the first source with the others stamped on it in
// order, or no new layer at all when a step fails.
std::int64_t flatten(gridline::Client &client, const std::string &m, gridline::Rect extent, const std::string &target,
                     const std::vector<std::string> &sources) {
    client.@@gl_clone_layer(«m, sources[0], target»);
    std::int64_t total = 0;
    try {
        for (std::size_t i = 1; i < sources.size(); i++)
            total += client.@@gl_stamp(«m, sources[i], extent, target, gridline::Point{0, 0}, 0»);
    } catch (const gridline::Error &) {
        client.@@gl_drop_layer(«m, target»);
        throw;
    }
    return total;
}

std::string command(gridline::Client &client, const std::string &m, gridline::Rect extent,
                    const std::vector<std::string> &f) {
    const std::string &cmd = f[0];
    std::ostringstream s;
    if (cmd == "new") {
        client.@@gl_add_layer(«m, f[1], num(f[2])»);
        s << "ok";
    } else if (cmd == "dup") {
        client.@@gl_clone_layer(«m, f[1], f[2]»);
        s << "ok";
    } else if (cmd == "rename") {
        client.@@gl_rename_layer(«m, f[1], f[2]»);
        s << "ok";
    } else if (cmd == "drop") {
        client.@@gl_drop_layer(«m, f[1]»);
        s << "ok";
    } else if (cmd == "layers") {
        s << "layers";
        for (const auto &name : client.@@gl_layers(«m»)) s << " " << name;
    } else if (cmd == "stamp" || cmd == "copy") {
        auto r = rect(num(f[2]), num(f[3]), num(f[4]), num(f[5]));
        gridline::Point at{num(f[7]), num(f[8])};
        s << "changed " << (cmd == "stamp" ? client.@@gl_stamp(«m, f[1], r, f[6], at, 0») : client.@@gl_copy_rect(«m, f[1], r, f[6], at»));
    } else if (cmd == "lock") {
        s << "lock " << client.@@gl_lock(«m, rect(num(f[1]), num(f[2]), num(f[3]), num(f[4]))»);
    } else if (cmd == "unlock") {
        client.@@gl_unlock(«m, num(f[1])»);
        s << "ok";
    } else if (cmd == "locks") {
        auto held = client.@@gl_locks(«m»);
        for (const auto &[id, r] : held) s << id << " " << r.x << " " << r.y << " " << r.x + r.w - 1 << " " << r.y + r.h - 1 << "\n";
        s << "locks " << held.size();
    } else if (cmd == "flatten") {
        s << "changed " << flatten(client, m, extent, f[1], std::vector<std::string>(f.begin() + 2, f.end()));
    }
    return s.str();
}

void run() {
    std::string line, word, m;
    std::getline(std::cin, line);
    std::istringstream head(line);
    head >> word >> m;
    auto client = gridline::connect();
    gridline::Rect extent;
    try {
        extent = client.@@gl_extent(«m»);
    } catch (const gridline::NotFound &) {
        std::cout << "no map\n";
        return;
    }
    std::ostringstream out;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (f.empty()) continue;
        try {
            out << command(client, m, extent, f) << "\n";
        } catch (const gridline::NotFound &) {
            out << "missing\n";
        } catch (const gridline::Conflict &) {
            out << "exists\n";
        } catch (const gridline::Full &) {
            out << "full\n";
        } catch (const gridline::OutOfBounds &) {
            out << "outside\n";
        } catch (const gridline::Locked &) {
            out << "locked\n";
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
