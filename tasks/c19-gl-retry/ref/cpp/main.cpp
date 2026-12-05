#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "gridline.hpp"

namespace {

constexpr int kTries = 3;

std::string word(const gridline::Error &e) {
    if (dynamic_cast<const gridline::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const gridline::NotFound *>(&e)) return "missing";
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

// Runs writes, trying each again at once while it is busy, and counts the calls.
struct Writer {
    gridline::Client client;
    std::string m;
    int calls = 0, busy = 0;

    std::int64_t write(const std::function<std::int64_t()> &fn) {
        for (int n = 1;; n++) {
            calls++;
            try {
                return fn();
            } catch (const gridline::Busy &) {
                busy++;
                if (n == kTries) throw;
            }
        }
    }

    std::string move(const std::string &layer, gridline::Rect src, gridline::Point at) {
        auto vals = client.@@gl_read_rect(«m, layer, src»);
        auto moved = write([&] { return client.@@gl_copy_rect(«m, layer, src, layer, at»); });
        std::vector<std::int64_t> left;
        for (auto y = src.y; y < src.y + src.h; y++)
            for (auto x = src.x; x < src.x + src.w; x++) {
                bool inside = at.x <= x && x < at.x + src.w && at.y <= y && y < at.y + src.h;
                left.push_back(inside ? vals[static_cast<std::size_t>((y - at.y) * src.w + x - at.x)] : 0);
            }
        std::ostringstream s;
        s << "moved " << moved;
        try {
            auto k = write([&] { return client.@@gl_write_rect(«m, layer, src, left»); });
            s << " cleared " << k;
        } catch (const gridline::Error &e) {
            s << " then " << word(e);
        }
        return s.str();
    }

    std::string command(const std::vector<std::string> &f) {
        const std::string &layer = f[1];
        std::vector<std::int64_t> n;
        for (std::size_t i = 2; i < f.size(); i++) {
            char *end = nullptr;
            auto v = std::strtoll(f[i].c_str(), &end, 10);
            if (*end == '\0') n.push_back(v);
        }
        std::function<std::int64_t()> fn;
        if (f[0] == "set") {
            gridline::Point p{n[0], n[1]};
            return "was " + std::to_string(write([&] { return client.@@gl_set(«m, layer, p, n[2]»); }));
        }
        if (f[0] == "move") return move(layer, rect(n), gridline::Point{n[4], n[5]});
        if (f[0] == "fill") {
            fn = [&] { return client.@@gl_fill_rect(«m, layer, rect(n), n[4]»); };
        } else if (f[0] == "flood") {
            fn = [&] { return client.@@gl_flood(«m, layer, gridline::Point{n[0], n[1]}, n[2]»); };
        } else if (f[0] == "recolor") {
            fn = [&] { return client.@@gl_replace(«m, layer, rect(n), n[4], n[5]»); };
        } else if (f[0] == "bump") {
            fn = [&] { return client.@@gl_shift(«m, layer, rect(n), n[4]»); };
        } else if (f[0] == "copy") {
            fn = [&] { return client.@@gl_copy_rect(«m, layer, rect(n), f[6], gridline::Point{n[4], n[5]}»); };
        } else {
            return "";
        }
        return "changed " + std::to_string(write(fn));
    }
};

void run() {
    std::string line, head;
    std::getline(std::cin, line);
    std::istringstream in(line);
    Writer w{gridline::connect(), ""};
    in >> head >> w.m;
    std::ostringstream out;
    while (std::getline(std::cin, line)) {
        std::istringstream words(line);
        std::vector<std::string> f;
        for (std::string x; words >> x;) f.push_back(x);
        if (f.empty()) continue;
        try {
            out << w.command(f) << "\n";
        } catch (const gridline::Error &e) {
            out << word(e) << "\n";
        }
    }
    out << "attempts " << w.calls << " busy " << w.busy << "\n";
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
