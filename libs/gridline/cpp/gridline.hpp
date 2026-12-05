// gridline: named maps of integer layers. See gridline.md.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace gridline {

// A cell: x is its column, y its row.
struct Point {
    std::int64_t x = 0;
    std::int64_t y = 0;
    bool operator==(const Point &) const = default;
};

// The cells from column x to x + w - 1 and row y to y + h - 1.
struct Rect {
    std::int64_t x = 0;
    std::int64_t y = 0;
    std::int64_t w = 0;
    std::int64_t h = 0;
    bool operator==(const Rect &) const = default;
};

struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct Invalid : Error {
    using Error::Error;
};
struct NotFound : Error {
    using Error::Error;
};
struct Conflict : Error {
    using Error::Error;
};
struct OutOfBounds : Error {
    using Error::Error;
};
struct Busy : Error {
    using Error::Error;
};
struct Locked : Error {
    using Error::Error;
};
struct Unreachable : Error {
    using Error::Error;
};
struct Full : Error {
    using Error::Error;
};

namespace detail {

inline constexpr std::int64_t kVmax = 999999999;
inline constexpr std::int64_t kCmax = 1000000;
inline constexpr std::int64_t kDimMax = 64;
inline constexpr std::size_t kMapsMax = 16;
inline constexpr std::size_t kLayersMax = 16;
inline constexpr std::size_t kLocksMax = 64;
inline constexpr std::int64_t kLineMax = 4096;
inline constexpr std::int64_t kNeighbours[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};

using Cells = std::vector<std::int64_t>;
using Idx = std::vector<std::size_t>;

struct Grid {
    std::int64_t w = 0, h = 0;
    std::map<std::string, Cells> layers;
    std::map<std::int64_t, Rect> locks;

    std::size_t index(Point p) const { return static_cast<std::size_t>(p.y * w + p.x); }
    Point point(std::size_t i) const {
        auto n = static_cast<std::int64_t>(i);
        return {n % w, n / w};
    }
    bool has(Point p) const { return p.x >= 0 && p.x < w && p.y >= 0 && p.y < h; }

    Cells &layer(const std::string &name) {
        auto it = layers.find(name);
        if (it == layers.end()) throw NotFound("no layer " + name);
        return it->second;
    }

    void inside(Point p) const {
        if (!has(p)) throw OutOfBounds("point outside the map");
    }

    void inside_rect(Rect r) const {
        if (r.x < 0 || r.y < 0 || r.w > w || r.h > h || r.x > w - r.w || r.y > h - r.h)
            throw OutOfBounds("rect outside the map");
    }

    Idx rect_idx(Rect r) const {
        Idx out;
        for (std::int64_t y = r.y; y < r.y + r.h; y++)
            for (std::int64_t x = r.x; x < r.x + r.w; x++) out.push_back(index({x, y}));
        return out;
    }

    Idx region(const Cells &cells, Point seed) const {
        std::size_t start = index(seed);
        std::int64_t want = cells[start];
        std::vector<bool> seen(cells.size());
        seen[start] = true;
        Idx todo{start}, out{start};
        while (!todo.empty()) {
            Point p = point(todo.back());
            todo.pop_back();
            for (const auto &d : kNeighbours) {
                Point q{p.x + d[0], p.y + d[1]};
                if (!has(q)) continue;
                std::size_t j = index(q);
                if (!seen[j] && cells[j] == want) {
                    seen[j] = true;
                    todo.push_back(j);
                    out.push_back(j);
                }
            }
        }
        return out;
    }

    Rect cover(const Idx &idx) const {
        std::int64_t x0 = w, y0 = h, x1 = -1, y1 = -1;
        for (auto i : idx) {
            Point p = point(i);
            x0 = std::min(x0, p.x);
            y0 = std::min(y0, p.y);
            x1 = std::max(x1, p.x);
            y1 = std::max(y1, p.y);
        }
        return {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
    }

    // A shortest path from a to b, or an empty one when b cannot be reached.
    std::vector<Point> bfs(const Cells &cells, Point a, Point b, std::int64_t wall) const {
        std::size_t ia = index(a), ib = index(b);
        if (cells[ia] >= wall || cells[ib] >= wall) return {};
        const std::size_t none = cells.size();
        std::vector<std::size_t> prev(cells.size(), none);
        std::vector<bool> seen(cells.size());
        seen[ia] = true;
        std::deque<std::size_t> queue{ia};
        while (!queue.empty()) {
            std::size_t i = queue.front();
            queue.pop_front();
            if (i == ib) {
                std::vector<Point> path;
                for (std::size_t k = ib; k != none; k = prev[k]) path.push_back(point(k));
                std::reverse(path.begin(), path.end());
                return path;
            }
            Point p = point(i);
            for (const auto &d : kNeighbours) {
                Point q{p.x + d[0], p.y + d[1]};
                if (!has(q)) continue;
                std::size_t j = index(q);
                if (!seen[j] && cells[j] < wall) {
                    seen[j] = true;
                    prev[j] = i;
                    queue.push_back(j);
                }
            }
        }
        return {};
    }
};

inline void check_name(const std::string &s) {
    bool ok = !s.empty() && s.size() <= 16 && std::all_of(s.begin(), s.end(), [](char c) {
                  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
              });
    if (!ok) throw Invalid("bad name " + s);
}

inline void check_value(std::int64_t v) {
    if (v < -kVmax || v > kVmax) throw Invalid("bad value " + std::to_string(v));
}

inline void check_rect(Rect r) {
    if (r.w < 1 || r.h < 1) throw Invalid("bad rect");
}

inline void check_line(const std::vector<Point> &pts) {
    if (pts.empty() || pts.size() > static_cast<std::size_t>(kLineMax)) throw Invalid("bad polyline");
}

inline void check_coord(Point p) {
    if (std::llabs(p.x) > kCmax || std::llabs(p.y) > kCmax) throw Invalid("coordinate out of range");
}

inline std::vector<Point> segment(Point a, Point b) {
    std::int64_t x0 = a.x, y0 = a.y;
    std::int64_t dx = std::llabs(b.x - x0), dy = -std::llabs(b.y - y0);
    std::int64_t sx = x0 < b.x ? 1 : -1, sy = y0 < b.y ? 1 : -1;
    std::int64_t err = dx + dy;
    std::vector<Point> out;
    for (;;) {
        out.push_back({x0, y0});
        if (x0 == b.x && y0 == b.y) return out;
        std::int64_t e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

// The length is known from the points, so an overlong polyline is refused
// before anything is traced.
inline std::vector<Point> cells_of(const std::vector<Point> &pts) {
    std::int64_t n = 1;
    for (std::size_t i = 1; i < pts.size(); i++)
        n += std::max(std::llabs(pts[i].x - pts[i - 1].x), std::llabs(pts[i].y - pts[i - 1].y));
    if (n > kLineMax) throw Invalid("polyline has too many cells");
    std::vector<Point> out{pts[0]};
    for (std::size_t i = 1; i < pts.size(); i++) {
        auto seg = segment(pts[i - 1], pts[i]);
        out.insert(out.end(), seg.begin() + 1, seg.end());
    }
    return out;
}

}  // namespace detail

class Client {
  private:
    std::map<std::string, detail::Grid> maps_;
    std::set<std::string> busy_;
    std::map<std::string, std::int64_t> attempts_;
    std::string save_;
    std::int64_t calls_ = 0;

    std::string dump() const {
        std::string out;
        for (const auto &[name, g] : maps_) {
            out += "map " + name + " " + std::to_string(g.w) + " " + std::to_string(g.h) + "\n";
            for (const auto &[id, r] : g.locks)
                out += "lock " + std::to_string(id) + " " + std::to_string(r.x) + " " + std::to_string(r.y) + " " +
                       std::to_string(r.w) + " " + std::to_string(r.h) + "\n";
            for (const auto &[lname, cells] : g.layers) {
                out += "layer " + lname + "\n";
                for (std::size_t i = 0; i < cells.size(); i++) {
                    if (i % static_cast<std::size_t>(g.w) == 0) out += "row";
                    out += " " + std::to_string(cells[i]);
                    if ((i + 1) % static_cast<std::size_t>(g.w) == 0) out += "\n";
                }
            }
        }
        return out;
    }

    void save() const {
        std::ofstream(save_) << dump() << "calls " << calls_ << "\n";
    }

    template <class F>
    auto run(F f) {
        calls_++;
        try {
            auto r = f();
            save();
            return r;
        } catch (...) {
            save();
            throw;
        }
    }

    detail::Grid &grid(const std::string &mapname) {
        auto it = maps_.find(mapname);
        if (it == maps_.end()) throw NotFound("no map " + mapname);
        return it->second;
    }

    std::pair<detail::Grid *, detail::Cells *> open(const std::string &mapname, const std::string &layer) {
        detail::check_name(mapname);
        detail::check_name(layer);
        auto &g = grid(mapname);
        return {&g, &g.layer(layer)};
    }

    std::pair<detail::Grid *, detail::Cells *> rect_call(const std::string &mapname, const std::string &layer, Rect r) {
        detail::check_rect(r);
        auto gc = open(mapname, layer);
        gc.first->inside_rect(r);
        return gc;
    }

    std::pair<detail::Grid *, detail::Cells *> seed_call(const std::string &mapname, const std::string &layer, Point p) {
        auto gc = open(mapname, layer);
        gc.first->inside(p);
        return gc;
    }

    detail::Idx line_call(const std::string &mapname, const std::string &layer, const std::vector<Point> &line) {
        detail::check_line(line);
        auto [g, cells] = open(mapname, layer);
        for (auto p : line) g->inside(p);
        detail::Idx idx;
        for (auto p : detail::cells_of(line)) idx.push_back(g->index(p));
        return idx;
    }

    std::vector<Point> path_call(const std::string &mapname, const std::string &layer, Point origin, Point target,
                                 std::int64_t wall) {
        detail::check_value(wall);
        auto [g, cells] = open(mapname, layer);
        g->inside(origin);
        g->inside(target);
        auto path = g->bfs(*cells, origin, target, wall);
        if (path.empty()) throw Unreachable("no path");
        return path;
    }

    // The shared tail of every write: the attempt, busy, locks, then the cells.
    std::int64_t commit(const std::string &mapname, const std::string &layer, detail::Grid &g, detail::Cells &cells,
                        const detail::Idx &idx, const detail::Cells &vals) {
        std::string key = mapname + " " + layer;
        std::int64_t n = ++attempts_[key];
        if (busy_.count(key + " " + std::to_string(n))) throw Busy("layer " + layer + " is busy");
        for (auto i : idx) {
            Point p = g.point(i);
            for (const auto &[id, r] : g.locks)
                if (p.x >= r.x && p.x < r.x + r.w && p.y >= r.y && p.y < r.y + r.h) throw Locked("cell is locked");
        }
        std::set<std::size_t> changed;
        for (std::size_t k = 0; k < idx.size(); k++) {
            if (cells[idx[k]] != vals[k]) changed.insert(idx[k]);
            cells[idx[k]] = vals[k];
        }
        return static_cast<std::int64_t>(changed.size());
    }

    std::int64_t copy_cells(const std::string &mapname, const std::string &src, Rect rect, const std::string &dst,
                            Point at, const std::int64_t *clear) {
        detail::check_name(mapname);
        detail::check_name(src);
        detail::check_name(dst);
        detail::check_rect(rect);
        if (clear) detail::check_value(*clear);
        auto &g = grid(mapname);
        const auto &scells = g.layer(src);
        auto &dcells = g.layer(dst);
        g.inside_rect(rect);
        g.inside_rect({at.x, at.y, rect.w, rect.h});
        detail::Idx idx;
        detail::Cells vals;
        for (std::int64_t dy = 0; dy < rect.h; dy++) {
            for (std::int64_t dx = 0; dx < rect.w; dx++) {
                std::int64_t v = scells[g.index({rect.x + dx, rect.y + dy})];
                if (!clear || v != *clear) {
                    idx.push_back(g.index({at.x + dx, at.y + dy}));
                    vals.push_back(v);
                }
            }
        }
        return commit(mapname, dst, g, dcells, idx, vals);
    }

  public:
    Client(const std::string &text, std::string save) : save_(std::move(save)) {
        std::istringstream in(text);
        std::string line;
        detail::Grid *g = nullptr;
        detail::Cells *cells = nullptr;
        while (std::getline(in, line)) {
            std::istringstream f(line);
            std::string op;
            f >> op;
            if (op == "map") {
                std::string name;
                f >> name;
                g = &maps_[name];
                f >> g->w >> g->h;
            } else if (op == "lock" && g) {
                std::int64_t id = 0;
                Rect r;
                f >> id >> r.x >> r.y >> r.w >> r.h;
                g->locks[id] = r;
            } else if (op == "layer" && g) {
                std::string name;
                f >> name;
                cells = &g->layers[name];
            } else if (op == "row" && cells) {
                for (std::int64_t v = 0; f >> v;) cells->push_back(v);
            } else if (op == "busy") {
                std::string m, l, k;
                f >> m >> l >> k;
                busy_.insert(m + " " + l + " " + k);
            }
        }
    }

    // Creates a map with no layers and no locks.
    void @@gl_create_map(«const std::string &mapname, std::int64_t width, std::int64_t height») {
        run([&] {
            detail::check_name(mapname);
            if (width < 1 || width > detail::kDimMax || height < 1 || height > detail::kDimMax)
                throw Invalid("bad size");
            if (maps_.count(mapname)) throw Conflict("map " + mapname + " exists");
            if (maps_.size() >= detail::kMapsMax) throw Full("too many maps");
            auto &g = maps_[mapname];
            g.w = width;
            g.h = height;
            return 0;
        });
    }

    // Deletes a map with its layers and locks.
    void @@gl_drop_map(«const std::string &mapname») {
        run([&] {
            detail::check_name(mapname);
            grid(mapname);
            maps_.erase(mapname);
            return 0;
        });
    }

    // The names of all maps, in ascending order.
    std::vector<std::string> @@gl_maps() {
        return run([&] {
            std::vector<std::string> out;
            for (const auto &kv : maps_) out.push_back(kv.first);
            return out;
        });
    }

    // The rect of the whole map.
    Rect @@gl_extent(«const std::string &mapname») {
        return run([&] {
            detail::check_name(mapname);
            auto &g = grid(mapname);
            return Rect{0, 0, g.w, g.h};
        });
    }

    // Adds a layer with every cell set to fill.
    void @@gl_add_layer(«const std::string &mapname, const std::string &layer, std::int64_t fill») {
        run([&] {
            detail::check_name(mapname);
            detail::check_name(layer);
            detail::check_value(fill);
            auto &g = grid(mapname);
            if (g.layers.count(layer)) throw Conflict("layer " + layer + " exists");
            if (g.layers.size() >= detail::kLayersMax) throw Full("too many layers");
            g.layers[layer] = detail::Cells(static_cast<std::size_t>(g.w * g.h), fill);
            return 0;
        });
    }

    // Deletes a layer.
    void @@gl_drop_layer(«const std::string &mapname, const std::string &layer») {
        run([&] {
            auto [g, cells] = open(mapname, layer);
            g->layers.erase(layer);
            return 0;
        });
    }

    // The names of the map's layers, in ascending order.
    std::vector<std::string> @@gl_layers(«const std::string &mapname») {
        return run([&] {
            detail::check_name(mapname);
            std::vector<std::string> out;
            for (const auto &kv : grid(mapname).layers) out.push_back(kv.first);
            return out;
        });
    }

    // Whether the map has the layer.
    bool @@gl_has_layer(«const std::string &mapname, const std::string &layer») {
        return run([&] {
            detail::check_name(mapname);
            detail::check_name(layer);
            return grid(mapname).layers.count(layer) > 0;
        });
    }

    // Renames a layer.
    void @@gl_rename_layer(«const std::string &mapname, const std::string &layer, const std::string &newname») {
        run([&] {
            detail::check_name(newname);
            auto [g, cells] = open(mapname, layer);
            if (g->layers.count(newname)) throw Conflict("layer " + newname + " exists");
            auto moved = std::move(*cells);
            g->layers.erase(layer);
            g->layers[newname] = std::move(moved);
            return 0;
        });
    }

    // Adds a layer newname holding a copy of layer.
    void @@gl_clone_layer(«const std::string &mapname, const std::string &layer, const std::string &newname») {
        run([&] {
            detail::check_name(newname);
            auto [g, cells] = open(mapname, layer);
            if (g->layers.count(newname)) throw Conflict("layer " + newname + " exists");
            if (g->layers.size() >= detail::kLayersMax) throw Full("too many layers");
            auto copy = *cells;
            g->layers[newname] = std::move(copy);
            return 0;
        });
    }

    // The value of one cell.
    std::int64_t @@gl_get(«const std::string &mapname, const std::string &layer, Point at») {
        return run([&] {
            auto [g, cells] = seed_call(mapname, layer, at);
            return (*cells)[g->index(at)];
        });
    }

    // The values of row y, left to right.
    std::vector<std::int64_t> @@gl_read_row(«const std::string &mapname, const std::string &layer, std::int64_t y») {
        return run([&] {
            auto [g, cells] = open(mapname, layer);
            if (y < 0 || y >= g->h) throw OutOfBounds("row outside the map");
            auto first = cells->begin() + y * g->w;
            return detail::Cells(first, first + g->w);
        });
    }

    // The values of a rect's cells, row by row from the top.
    std::vector<std::int64_t> @@gl_read_rect(«const std::string &mapname, const std::string &layer, Rect rect») {
        return run([&] {
            auto [g, cells] = rect_call(mapname, layer, rect);
            detail::Cells out;
            for (auto i : g->rect_idx(rect)) out.push_back((*cells)[i]);
            return out;
        });
    }

    // The values of a polyline's cells, in order, repeats included.
    std::vector<std::int64_t> @@gl_read_line(«const std::string &mapname, const std::string &layer, const std::vector<Point> &line») {
        return run([&] {
            auto idx = line_call(mapname, layer, line);
            const auto &cells = grid(mapname).layer(layer);
            detail::Cells out;
            for (auto i : idx) out.push_back(cells[i]);
            return out;
        });
    }

    // The sum of a rect's values.
    std::int64_t @@gl_sum(«const std::string &mapname, const std::string &layer, Rect rect») {
        return run([&] {
            auto [g, cells] = rect_call(mapname, layer, rect);
            std::int64_t s = 0;
            for (auto i : g->rect_idx(rect)) s += (*cells)[i];
            return s;
        });
    }

    // The smallest and the largest of a rect's values.
    std::pair<std::int64_t, std::int64_t> @@gl_extrema(«const std::string &mapname, const std::string &layer, Rect rect») {
        return run([&] {
            auto [g, cells] = rect_call(mapname, layer, rect);
            std::pair<std::int64_t, std::int64_t> out{detail::kVmax, -detail::kVmax};
            for (auto i : g->rect_idx(rect)) {
                out.first = std::min(out.first, (*cells)[i]);
                out.second = std::max(out.second, (*cells)[i]);
            }
            return out;
        });
    }

    // How many of a rect's cells hold value.
    std::int64_t @@gl_count(«const std::string &mapname, const std::string &layer, Rect rect, std::int64_t value») {
        return run([&] {
            detail::check_value(value);
            auto [g, cells] = rect_call(mapname, layer, rect);
            std::int64_t n = 0;
            for (auto i : g->rect_idx(rect)) n += (*cells)[i] == value;
            return n;
        });
    }

    // The first cell holding value at or after start, row by row.
    Point @@gl_find(«const std::string &mapname, const std::string &layer, std::int64_t value, Point start») {
        return run([&] {
            detail::check_value(value);
            auto [g, cells] = seed_call(mapname, layer, start);
            for (std::size_t i = g->index(start); i < cells->size(); i++)
                if ((*cells)[i] == value) return g->point(i);
            throw NotFound("no cell holds " + std::to_string(value));
        });
    }

    // The number of cells in the seed's region.
    std::int64_t @@gl_region_size(«const std::string &mapname, const std::string &layer, Point seed») {
        return run([&] {
            auto [g, cells] = seed_call(mapname, layer, seed);
            return static_cast<std::int64_t>(g->region(*cells, seed).size());
        });
    }

    // The smallest rect holding the seed's region.
    Rect @@gl_region_bounds(«const std::string &mapname, const std::string &layer, Point seed») {
        return run([&] {
            auto [g, cells] = seed_call(mapname, layer, seed);
            return g->cover(g->region(*cells, seed));
        });
    }

    // The smallest rect holding every cell whose value is value.
    Rect @@gl_bounds(«const std::string &mapname, const std::string &layer, std::int64_t value») {
        return run([&] {
            detail::check_value(value);
            auto [g, cells] = open(mapname, layer);
            detail::Idx idx;
            for (std::size_t i = 0; i < cells->size(); i++)
                if ((*cells)[i] == value) idx.push_back(i);
            if (idx.empty()) throw NotFound("no cell holds " + std::to_string(value));
            return g->cover(idx);
        });
    }

    // The cells of the line from origin to target.
    std::vector<Point> @@gl_trace(«Point origin, Point target») {
        return run([&] {
            detail::check_coord(origin);
            detail::check_coord(target);
            if (std::max(std::llabs(target.x - origin.x), std::llabs(target.y - origin.y)) + 1 > detail::kLineMax)
                throw Invalid("line has too many cells");
            return detail::segment(origin, target);
        });
    }

    // The distance between two points: "manhattan", "chebyshev" or "euclid2".
    std::int64_t @@gl_distance(«Point a, Point b, const std::string &metric») {
        return run([&] {
            detail::check_coord(a);
            detail::check_coord(b);
            std::int64_t dx = std::llabs(b.x - a.x), dy = std::llabs(b.y - a.y);
            if (metric == "manhattan") return dx + dy;
            if (metric == "chebyshev") return std::max(dx, dy);
            if (metric == "euclid2") return dx * dx + dy * dy;
            throw Invalid("bad metric " + metric);
        });
    }

    // The first cell after origin, up to target, whose value is at least opaque.
    Point @@gl_first_hit(«const std::string &mapname, const std::string &layer, Point origin, Point target, std::int64_t opaque») {
        return run([&] {
            detail::check_value(opaque);
            auto [g, cells] = open(mapname, layer);
            g->inside(origin);
            g->inside(target);
            auto seg = detail::segment(origin, target);
            for (std::size_t k = 1; k < seg.size(); k++)
                if ((*cells)[g->index(seg[k])] >= opaque) return seg[k];
            throw NotFound("nothing in the way");
        });
    }

    // The sum of a polyline's values without its first cell.
    std::int64_t @@gl_path_cost(«const std::string &mapname, const std::string &layer, const std::vector<Point> &line») {
        return run([&] {
            auto idx = line_call(mapname, layer, line);
            const auto &cells = grid(mapname).layer(layer);
            std::int64_t s = 0;
            for (std::size_t k = 1; k < idx.size(); k++) s += cells[idx[k]];
            return s;
        });
    }

    // The fewest steps of a path from origin to target.
    std::int64_t @@gl_steps(«const std::string &mapname, const std::string &layer, Point origin, Point target, std::int64_t wall») {
        return run([&] { return static_cast<std::int64_t>(path_call(mapname, layer, origin, target, wall).size()) - 1; });
    }

    // A pinned path with the fewest steps: every cell from origin to target.
    std::vector<Point> @@gl_route(«const std::string &mapname, const std::string &layer, Point origin, Point target, std::int64_t wall») {
        return run([&] { return path_call(mapname, layer, origin, target, wall); });
    }

    // Writes one cell; returns the value it held before.
    std::int64_t @@gl_set(«const std::string &mapname, const std::string &layer, Point at, std::int64_t value») {
        return run([&] {
            detail::check_value(value);
            auto [g, cells] = seed_call(mapname, layer, at);
            std::int64_t old = (*cells)[g->index(at)];
            commit(mapname, layer, *g, *cells, {g->index(at)}, {value});
            return old;
        });
    }

    // Sets every cell of the rect to value; returns how many changed.
    std::int64_t @@gl_fill_rect(«const std::string &mapname, const std::string &layer, Rect rect, std::int64_t value») {
        return run([&] {
            detail::check_value(value);
            auto [g, cells] = rect_call(mapname, layer, rect);
            auto idx = g->rect_idx(rect);
            return commit(mapname, layer, *g, *cells, idx, detail::Cells(idx.size(), value));
        });
    }

    // Sets every cell of a polyline to value; returns how many changed.
    std::int64_t @@gl_fill_line(«const std::string &mapname, const std::string &layer, const std::vector<Point> &line, std::int64_t value») {
        return run([&] {
            detail::check_value(value);
            auto idx = line_call(mapname, layer, line);
            auto &g = grid(mapname);
            return commit(mapname, layer, g, g.layer(layer), idx, detail::Cells(idx.size(), value));
        });
    }

    // Sets every cell of the seed's region to value; returns how many changed.
    std::int64_t @@gl_flood(«const std::string &mapname, const std::string &layer, Point seed, std::int64_t value») {
        return run([&] {
            detail::check_value(value);
            auto [g, cells] = seed_call(mapname, layer, seed);
            auto idx = g->region(*cells, seed);
            return commit(mapname, layer, *g, *cells, idx, detail::Cells(idx.size(), value));
        });
    }

    // Sets the cells of the rect that hold was to now; returns how many changed.
    std::int64_t @@gl_replace(«const std::string &mapname, const std::string &layer, Rect rect, std::int64_t was, std::int64_t now») {
        return run([&] {
            detail::check_value(was);
            detail::check_value(now);
            auto [g, cells] = rect_call(mapname, layer, rect);
            detail::Idx idx;
            for (auto i : g->rect_idx(rect))
                if ((*cells)[i] == was) idx.push_back(i);
            return commit(mapname, layer, *g, *cells, idx, detail::Cells(idx.size(), now));
        });
    }

    // Adds delta to every cell of the rect; returns how many changed.
    std::int64_t @@gl_shift(«const std::string &mapname, const std::string &layer, Rect rect, std::int64_t delta») {
        return run([&] {
            detail::check_value(delta);
            auto [g, cells] = rect_call(mapname, layer, rect);
            auto idx = g->rect_idx(rect);
            detail::Cells vals;
            for (auto i : idx) {
                vals.push_back((*cells)[i] + delta);
                if (vals.back() < -detail::kVmax || vals.back() > detail::kVmax)
                    throw Invalid("a shifted value is out of range");
            }
            return commit(mapname, layer, *g, *cells, idx, vals);
        });
    }

    // Sets the rect's cells to values, row by row; returns how many changed.
    std::int64_t @@gl_write_rect(«const std::string &mapname, const std::string &layer, Rect rect, const std::vector<std::int64_t> &values») {
        return run([&] {
            auto [g, cells] = rect_call(mapname, layer, rect);
            if (static_cast<std::int64_t>(values.size()) != rect.w * rect.h) throw Invalid("wrong number of values");
            for (auto v : values) detail::check_value(v);
            return commit(mapname, layer, *g, *cells, g->rect_idx(rect), values);
        });
    }

    // Copies a rect of layer src to the same-sized rect at `at` on layer dst; returns how many changed.
    std::int64_t @@gl_copy_rect(«const std::string &mapname, const std::string &src, Rect rect, const std::string &dst, Point at») {
        return run([&] { return copy_cells(mapname, src, rect, dst, at, nullptr); });
    }

    // As copying, but only the cells whose source value is not clear.
    std::int64_t @@gl_stamp(«const std::string &mapname, const std::string &src, Rect rect, const std::string &dst, Point at, std::int64_t clear») {
        return run([&] { return copy_cells(mapname, src, rect, dst, at, &clear); });
    }

    // Locks a rect; returns its number.
    std::int64_t @@gl_lock(«const std::string &mapname, Rect rect») {
        return run([&] {
            detail::check_name(mapname);
            detail::check_rect(rect);
            auto &g = grid(mapname);
            g.inside_rect(rect);
            if (g.locks.size() >= detail::kLocksMax) throw Full("too many locks");
            std::int64_t n = g.locks.empty() ? 1 : g.locks.rbegin()->first + 1;
            g.locks[n] = rect;
            return n;
        });
    }

    // Removes a lock.
    void @@gl_unlock(«const std::string &mapname, std::int64_t id») {
        run([&] {
            detail::check_name(mapname);
            auto &g = grid(mapname);
            if (!g.locks.erase(id)) throw NotFound("no lock " + std::to_string(id));
            return 0;
        });
    }

    // The map's locks as number and rect, in ascending order of number.
    std::vector<std::pair<std::int64_t, Rect>> @@gl_locks(«const std::string &mapname») {
        return run([&] {
            detail::check_name(mapname);
            const auto &g = grid(mapname);
            return std::vector<std::pair<std::int64_t, Rect>>(g.locks.begin(), g.locks.end());
        });
    }

    // Whether any lock holds the cell.
    bool @@gl_is_locked(«const std::string &mapname, Point at») {
        return run([&] {
            detail::check_name(mapname);
            auto &g = grid(mapname);
            g.inside(at);
            for (const auto &[id, r] : g.locks)
                if (at.x >= r.x && at.x < r.x + r.w && at.y >= r.y && at.y < r.y + r.h) return true;
            return false;
        });
    }
};

// Loads the store. Not counted as a call.
inline Client connect() {
    std::ifstream in("gridline_fixture.txt");
    std::stringstream ss;
    ss << in.rdbuf();
    return Client(ss.str(), "gridline_state.txt");
}

}  // namespace gridline
