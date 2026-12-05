// quant: exact integer quantities, a unit registry, registers and series. See quant.md.
#pragma once

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace quant {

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
struct Denied : Error {
    using Error::Error;
};
struct Busy : Error {
    using Error::Error;
};
struct Mismatch : Error {
    using Error::Error;
};
struct Inexact : Error {
    using Error::Error;
};
struct Insufficient : Error {
    using Error::Error;
};
struct Overflow : Error {
    using Error::Error;
};
struct Full : Error {
    using Error::Error;
};

// An integer amount of a unit. Compare quantities of different units with the client.
struct Quantity {
    std::int64_t amount = 0;
    std::string unit;

    Quantity() = default;
    Quantity(std::int64_t a, std::string u) : amount(a), unit(std::move(u)) {}
    bool operator==(const Quantity &) const = default;
};

namespace detail {

inline constexpr std::int64_t kLimit = 1000000000;
inline constexpr std::int64_t kFactorMax = 10000;
inline constexpr std::size_t kMaxDimensions = 64;
inline constexpr std::size_t kMaxUnits = 256;
inline constexpr std::size_t kMaxReadings = 10000;

struct UnitDef {
    std::string dim;
    std::int64_t num = 1, den = 1;
};

inline const std::map<std::string, std::string> &builtin_dims() {
    static const std::map<std::string, std::string> m = {{"length", "m"}, {"mass", "g"}, {"time", "s"}, {"volume", "ml"}};
    return m;
}

inline const std::map<std::string, UnitDef> &builtin_units() {
    static const std::map<std::string, UnitDef> m = {
        {"m", {"length", 1, 1}},       {"km", {"length", 1000, 1}},  {"cm", {"length", 1, 100}},
        {"mm", {"length", 1, 1000}},   {"in", {"length", 127, 5000}}, {"ft", {"length", 381, 1250}},
        {"yd", {"length", 1143, 1250}}, {"g", {"mass", 1, 1}},        {"kg", {"mass", 1000, 1}},
        {"mg", {"mass", 1, 1000}},     {"s", {"time", 1, 1}},         {"ms", {"time", 1, 1000}},
        {"min", {"time", 60, 1}},      {"h", {"time", 3600, 1}},      {"ml", {"volume", 1, 1}},
        {"cl", {"volume", 10, 1}},     {"l", {"volume", 1000, 1}},
    };
    return m;
}

inline bool lower(char c) { return c >= 'a' && c <= 'z'; }
inline bool alpha(char c) { return lower(c) || (c >= 'A' && c <= 'Z'); }
inline bool digit(char c) { return c >= '0' && c <= '9'; }

inline bool valid_unit(const std::string &s) {
    return !s.empty() && s.size() <= 8 && alpha(s[0]) &&
           std::all_of(s.begin(), s.end(), [](char c) { return alpha(c) || digit(c) || c == '_'; });
}

inline bool valid_dim(const std::string &s) {
    return !s.empty() && s.size() <= 12 && std::all_of(s.begin(), s.end(), lower);
}

inline bool valid_name(const std::string &s) {
    return !s.empty() && s.size() <= 16 && lower(s[0]) &&
           std::all_of(s.begin(), s.end(), [](char c) { return lower(c) || digit(c) || c == '_'; });
}

inline void check(bool ok, const std::string &what) {
    if (!ok) throw Invalid("bad " + what);
}

inline void check_qty(const Quantity &q) {
    check(valid_unit(q.unit), "unit " + q.unit);
    check(q.amount >= -kLimit && q.amount <= kLimit, "amount " + std::to_string(q.amount));
}

inline void check_mode(const std::string &m) {
    check(m == "floor" || m == "ceil" || m == "nearest" || m == "exact", "mode " + m);
}

inline std::int64_t gcd(std::int64_t a, std::int64_t b) {
    while (b != 0) {
        std::int64_t t = a % b;
        a = b;
        b = t;
    }
    return a;
}

// n / d rounded by mode, for d > 0.
inline std::int64_t div_round(std::int64_t n, std::int64_t d, const std::string &mode) {
    std::int64_t q = n / d, r = n % d;
    if (r < 0) {
        q--;
        r += d;
    }
    if (r == 0) return q;
    if (mode == "exact") throw Inexact(std::to_string(n) + "/" + std::to_string(d) + " is not whole");
    if (mode == "ceil" || (mode == "nearest" && (2 * r > d || (2 * r == d && q % 2 != 0)))) return q + 1;
    return q;
}

inline std::int64_t bounded(std::int64_t v) {
    if (v < -kLimit || v > kLimit) throw Overflow(std::to_string(v) + " is out of range");
    return v;
}

}  // namespace detail

class Client {
  private:
    std::int64_t capacity_ = 100;
    std::map<std::string, std::string> dims_;
    std::map<std::string, detail::UnitDef> units_;
    std::map<std::string, Quantity> regs_;
    std::set<std::string> sealed_;
    std::map<std::string, std::int64_t> jams_;
    std::map<std::string, std::vector<Quantity>> series_;
    std::string save_;
    std::int64_t calls_ = 0;

    std::string dump() const {
        std::string out = "capacity " + std::to_string(capacity_) + "\n";
        std::set<std::string> bases;
        for (const auto &[d, b] : dims_) {
            bases.insert(b);
            if (!detail::builtin_dims().count(d)) out += "dimension " + d + " " + b + "\n";
        }
        for (const auto &[u, def] : units_) {
            if (detail::builtin_units().count(u) || bases.count(u)) continue;
            out += "unit " + u + " " + def.dim + " " + std::to_string(def.num) + " " + std::to_string(def.den) + "\n";
        }
        for (const auto &[r, q] : regs_)
            out += "register " + r + " " + std::to_string(q.amount) + " " + q.unit + (sealed_.count(r) ? " sealed" : "") + "\n";
        for (const auto &[r, n] : jams_)
            if (n > 0) out += "jam " + r + " " + std::to_string(n) + "\n";
        for (const auto &[s, log] : series_) {
            out += "series " + s + "\n";
            for (const auto &q : log) out += "reading " + std::to_string(q.amount) + " " + q.unit + "\n";
        }
        return out;
    }

    void persist() const {
        if (!save_.empty()) std::ofstream(save_) << dump() << "calls " << calls_ << "\n";
    }

    template <class F>
    auto run(F f) {
        calls_++;
        try {
            auto r = f();
            persist();
            return r;
        } catch (...) {
            persist();
            throw;
        }
    }

    const detail::UnitDef &unit_def(const std::string &u) const {
        auto it = units_.find(u);
        if (it == units_.end()) throw NotFound("no unit " + u);
        return it->second;
    }

    const std::string &dim_base(const std::string &d) const {
        detail::check(detail::valid_dim(d), "dimension " + d);
        auto it = dims_.find(d);
        if (it == dims_.end()) throw NotFound("no dimension " + d);
        return it->second;
    }

    Quantity &reg_value(const std::string &name) {
        auto it = regs_.find(name);
        if (it == regs_.end()) throw NotFound("no register " + name);
        return it->second;
    }

    void guard_write(const std::string &name) {
        if (sealed_.count(name)) throw Denied("register " + name + " is sealed");
        auto it = jams_.find(name);
        if (it != jams_.end() && it->second > 0) {
            it->second--;
            throw Busy("register " + name + " is busy");
        }
    }

    // q's amount in unit, rounded by mode; the caller checks overflow.
    std::int64_t amount_in(const Quantity &q, const std::string &unit, const std::string &mode) const {
        const auto &from = unit_def(q.unit);
        const auto &to = unit_def(unit);
        if (from.dim != to.dim) throw Mismatch(q.unit + " is " + from.dim + ", " + unit + " is " + to.dim);
        return detail::div_round(q.amount * from.num * to.den, from.den * to.num, mode);
    }

    Quantity combine(const Quantity &a, const Quantity &b, std::int64_t sign) const {
        detail::check_qty(a);
        detail::check_qty(b);
        unit_def(a.unit);
        unit_def(b.unit);
        std::int64_t v = amount_in(b, a.unit, "exact");
        return Quantity(detail::bounded(a.amount + sign * v), a.unit);
    }

    Quantity shift(const std::string &name, const Quantity &q, std::int64_t sign) {
        detail::check(detail::valid_name(name), "register name " + name);
        detail::check_qty(q);
        Quantity &cur = reg_value(name);
        unit_def(q.unit);
        guard_write(name);
        std::int64_t v = cur.amount + sign * amount_in(q, cur.unit, "exact");
        if (sign < 0 && v < 0) throw Insufficient("register " + name + " holds " + std::to_string(cur.amount));
        cur.amount = detail::bounded(v);
        return cur;
    }

    std::vector<Quantity> &series_of(const std::string &series) {
        detail::check(detail::valid_name(series), "series name " + series);
        auto it = series_.find(series);
        if (it == series_.end()) throw NotFound("no series " + series);
        return it->second;
    }

  public:
    Client(const std::string &text, std::string save)
        : dims_(detail::builtin_dims()), units_(detail::builtin_units()), save_(std::move(save)) {
        std::istringstream in(text);
        std::string line;
        std::vector<Quantity> *cur = nullptr;
        while (std::getline(in, line)) {
            std::istringstream f(line);
            std::vector<std::string> w;
            for (std::string x; f >> x;) w.push_back(x);
            if (w.size() < 2) continue;
            if (w[0] == "capacity") {
                capacity_ = std::stoll(w[1]);
            } else if (w[0] == "dimension" && w.size() >= 3) {
                dims_[w[1]] = w[2];
                units_[w[2]] = {w[1], 1, 1};
            } else if (w[0] == "unit" && w.size() >= 5) {
                units_[w[1]] = {w[2], std::stoll(w[3]), std::stoll(w[4])};
            } else if (w[0] == "register" && w.size() >= 4) {
                regs_[w[1]] = Quantity(std::stoll(w[2]), w[3]);
                if (w.size() >= 5 && w[4] == "sealed") sealed_.insert(w[1]);
            } else if (w[0] == "jam" && w.size() >= 3) {
                jams_[w[1]] = std::stoll(w[2]);
            } else if (w[0] == "series") {
                cur = &series_[w[1]];
            } else if (w[0] == "reading" && w.size() >= 3 && cur) {
                cur->emplace_back(std::stoll(w[1]), w[2]);
            }
        }
    }

    // All dimension names, ascending.
    std::vector<std::string> @@qu_dimensions() {
        return run([&] {
            std::vector<std::string> out;
            for (const auto &kv : dims_) out.push_back(kv.first);
            return out;
        });
    }

    // The names of a dimension's units, ascending.
    std::vector<std::string> @@qu_units(«const std::string &dimension») {
        return run([&] {
            dim_base(dimension);
            std::vector<std::string> out;
            for (const auto &[u, def] : units_)
                if (def.dim == dimension) out.push_back(u);
            return out;
        });
    }

    // The name of a unit's dimension.
    std::string @@qu_dimension_of(«const std::string &unit») {
        return run([&] {
            detail::check(detail::valid_unit(unit), "unit " + unit);
            return unit_def(unit).dim;
        });
    }

    // A unit's factor as (num, den) of its dimension's base unit.
    std::pair<std::int64_t, std::int64_t> @@qu_factor(«const std::string &unit») {
        return run([&] {
            detail::check(detail::valid_unit(unit), "unit " + unit);
            const auto &d = unit_def(unit);
            return std::make_pair(d.num, d.den);
        });
    }

    // The name of a dimension's base unit.
    std::string @@qu_base_unit(«const std::string &dimension») {
        return run([&] { return dim_base(dimension); });
    }

    // Defines a unit as num/den of an existing unit.
    void @@qu_define_unit(«const std::string &name, const std::string &base, std::int64_t num, std::int64_t den») {
        run([&] {
            detail::check(detail::valid_unit(name), "unit " + name);
            detail::check(detail::valid_unit(base), "unit " + base);
            detail::check(num >= 1 && num <= detail::kFactorMax && den >= 1 && den <= detail::kFactorMax, "factor");
            detail::UnitDef b = unit_def(base);
            if (units_.count(name)) throw Conflict("unit " + name + " exists");
            std::int64_t n = b.num * num, m = b.den * den, g = detail::gcd(n, m);
            n /= g;
            m /= g;
            if (n > detail::kFactorMax || m > detail::kFactorMax) throw Overflow("factor is too large");
            if (units_.size() >= detail::kMaxUnits) throw Full("too many units");
            units_[name] = {b.dim, n, m};
            return 0;
        });
    }

    // Creates a dimension with a new base unit.
    void @@qu_define_dimension(«const std::string &dimension, const std::string &unit») {
        run([&] {
            detail::check(detail::valid_dim(dimension), "dimension " + dimension);
            detail::check(detail::valid_unit(unit), "unit " + unit);
            if (dims_.count(dimension)) throw Conflict("dimension " + dimension + " exists");
            if (units_.count(unit)) throw Conflict("unit " + unit + " exists");
            if (dims_.size() >= detail::kMaxDimensions || units_.size() >= detail::kMaxUnits)
                throw Full("too many dimensions or units");
            dims_[dimension] = unit;
            units_[unit] = {dimension, 1, 1};
            return 0;
        });
    }

    // Removes a unit that nothing uses.
    void @@qu_remove_unit(«const std::string &name») {
        run([&] {
            detail::check(detail::valid_unit(name), "unit " + name);
            const auto &d = unit_def(name);
            if (detail::builtin_units().count(name) || dims_.at(d.dim) == name) throw Denied("unit " + name + " cannot be removed");
            for (const auto &kv : regs_)
                if (kv.second.unit == name) throw Conflict("unit " + name + " is in use");
            for (const auto &kv : series_)
                for (const auto &q : kv.second)
                    if (q.unit == name) throw Conflict("unit " + name + " is in use");
            units_.erase(name);
            return 0;
        });
    }

    // A checked quantity.
    Quantity @@qu_make(«std::int64_t amount, const std::string &unit») {
        return run([&] {
            Quantity q(amount, unit);
            detail::check_qty(q);
            unit_def(unit);
            return q;
        });
    }

    // Reads "AMOUNT UNIT".
    Quantity @@qu_parse(«const std::string &text») {
        return run([&] {
            std::size_t i = text.empty() || text[0] != '-' ? 0 : 1, j = i;
            while (j < text.size() && detail::digit(text[j])) j++;
            std::size_t nd = j - i;
            bool ok = nd >= 1 && nd <= 10 && !(text[i] == '0' && nd > 1) && j < text.size() && text[j] == ' ';
            std::string unit = ok ? text.substr(j + 1) : "";
            if (!ok || !detail::valid_unit(unit)) throw Invalid("bad quantity text " + text);
            std::int64_t v = std::stoll(text.substr(i, nd));
            if (v > detail::kLimit) throw Invalid("amount out of range in " + text);
            unit_def(unit);
            return Quantity(i == 1 ? -v : v, unit);
        });
    }

    // Writes "AMOUNT UNIT".
    std::string @@qu_format(«const Quantity &q») {
        return run([&] {
            detail::check_qty(q);
            unit_def(q.unit);
            return std::to_string(q.amount) + " " + q.unit;
        });
    }

    // q in another unit of its dimension, rounded by mode.
    Quantity @@qu_convert(«const Quantity &q, const std::string &unit, const std::string &mode») {
        return run([&] {
            detail::check_qty(q);
            detail::check(detail::valid_unit(unit), "unit " + unit);
            detail::check_mode(mode);
            unit_def(q.unit);
            unit_def(unit);
            return Quantity(detail::bounded(amount_in(q, unit, mode)), unit);
        });
    }

    // a + b in a's unit.
    Quantity @@qu_add(«const Quantity &a, const Quantity &b») {
        return run([&] { return combine(a, b, 1); });
    }

    // a - b in a's unit.
    Quantity @@qu_sub(«const Quantity &a, const Quantity &b») {
        return run([&] { return combine(a, b, -1); });
    }

    // q * num / den in q's unit, rounded by mode.
    Quantity @@qu_scale(«const Quantity &q, std::int64_t num, std::int64_t den, const std::string &mode») {
        return run([&] {
            detail::check_qty(q);
            detail::check(num >= -detail::kFactorMax && num <= detail::kFactorMax, "numerator");
            detail::check(den >= 1 && den <= detail::kFactorMax, "denominator");
            detail::check_mode(mode);
            unit_def(q.unit);
            return Quantity(detail::bounded(detail::div_round(q.amount * num, den, mode)), q.unit);
        });
    }

    // -1, 0 or 1 as a is less than, equal to or greater than b.
    std::int64_t @@qu_compare(«const Quantity &a, const Quantity &b») {
        return run([&] {
            detail::check_qty(a);
            detail::check_qty(b);
            const auto &da = unit_def(a.unit);
            const auto &db = unit_def(b.unit);
            if (da.dim != db.dim) throw Mismatch(a.unit + " is " + da.dim + ", " + b.unit + " is " + db.dim);
            std::int64_t x = a.amount * da.num * db.den, y = b.amount * db.num * da.den;
            return static_cast<std::int64_t>((x > y) - (x < y));
        });
    }

    // Sets a register, creating it if needed.
    void @@qu_store(«const std::string &name, const Quantity &q») {
        run([&] {
            detail::check(detail::valid_name(name), "register name " + name);
            detail::check_qty(q);
            unit_def(q.unit);
            guard_write(name);
            if (!regs_.count(name) && static_cast<std::int64_t>(regs_.size()) >= capacity_) throw Full("no free register");
            regs_[name] = q;
            return 0;
        });
    }

    // A register's quantity.
    Quantity @@qu_load(«const std::string &name») {
        return run([&] {
            detail::check(detail::valid_name(name), "register name " + name);
            return reg_value(name);
        });
    }

    // Removes a register.
    void @@qu_clear(«const std::string &name») {
        run([&] {
            detail::check(detail::valid_name(name), "register name " + name);
            reg_value(name);
            guard_write(name);
            regs_.erase(name);
            return 0;
        });
    }

    // Whether a register exists.
    bool @@qu_exists(«const std::string &name») {
        return run([&] {
            detail::check(detail::valid_name(name), "register name " + name);
            return regs_.count(name) > 0;
        });
    }

    // Up to limit register names with the prefix that sort after `after`, ascending.
    std::vector<std::string> @@qu_registers(«const std::string &prefix, const std::string &after, std::int64_t limit») {
        return run([&] {
            detail::check(limit >= 1 && limit <= 100, "limit " + std::to_string(limit));
            std::vector<std::string> out;
            for (const auto &kv : regs_) {
                if (static_cast<std::int64_t>(out.size()) == limit) break;
                if (kv.first.compare(0, prefix.size(), prefix) == 0 && kv.first > after) out.push_back(kv.first);
            }
            return out;
        });
    }

    // Adds q to a register in the register's unit.
    Quantity @@qu_deposit(«const std::string &name, const Quantity &q») {
        return run([&] { return shift(name, q, 1); });
    }

    // Subtracts q from a register in the register's unit.
    Quantity @@qu_withdraw(«const std::string &name, const Quantity &q») {
        return run([&] { return shift(name, q, -1); });
    }

    // Converts a register's quantity to another unit.
    Quantity @@qu_rebase(«const std::string &name, const std::string &unit, const std::string &mode») {
        return run([&] {
            detail::check(detail::valid_name(name), "register name " + name);
            detail::check(detail::valid_unit(unit), "unit " + unit);
            detail::check_mode(mode);
            Quantity &cur = reg_value(name);
            unit_def(unit);
            guard_write(name);
            cur = Quantity(detail::bounded(amount_in(cur, unit, mode)), unit);
            return cur;
        });
    }

    // Seals a register against writes.
    void @@qu_seal(«const std::string &name») {
        run([&] {
            detail::check(detail::valid_name(name), "register name " + name);
            reg_value(name);
            if (!sealed_.insert(name).second) throw Conflict("register " + name + " is sealed");
            return 0;
        });
    }

    // Unseals a register.
    void @@qu_unseal(«const std::string &name») {
        run([&] {
            detail::check(detail::valid_name(name), "register name " + name);
            reg_value(name);
            if (!sealed_.erase(name)) throw Conflict("register " + name + " is not sealed");
            return 0;
        });
    }

    // Appends a reading and returns its index.
    std::int64_t @@qu_record(«const std::string &series, const Quantity &q») {
        return run([&] {
            detail::check(detail::valid_name(series), "series name " + series);
            detail::check_qty(q);
            const auto &d = unit_def(q.unit);
            auto it = series_.find(series);
            if (it != series_.end() && !it->second.empty() && unit_def(it->second.front().unit).dim != d.dim)
                throw Mismatch("series " + series + " is not " + d.dim);
            if (it != series_.end() && it->second.size() >= detail::kMaxReadings) throw Full("series " + series + " is full");
            auto &log = series_[series];
            log.push_back(q);
            return static_cast<std::int64_t>(log.size()) - 1;
        });
    }

    // Up to limit readings from index start on.
    std::vector<Quantity> @@qu_readings(«const std::string &series, std::int64_t start, std::int64_t limit») {
        return run([&] {
            detail::check(detail::valid_name(series), "series name " + series);
            detail::check(limit >= 1 && limit <= 100, "limit " + std::to_string(limit));
            const auto &log = series_of(series);
            detail::check(start >= 0 && start <= static_cast<std::int64_t>(log.size()), "start " + std::to_string(start));
            auto end = std::min(start + limit, static_cast<std::int64_t>(log.size()));
            return std::vector<Quantity>(log.begin() + start, log.begin() + end);
        });
    }

    // The number of readings in a series.
    std::int64_t @@qu_series_length(«const std::string &series») {
        return run([&] { return static_cast<std::int64_t>(series_of(series).size()); });
    }

    // Keeps a series' first length readings.
    void @@qu_truncate(«const std::string &series, std::int64_t length») {
        run([&] {
            auto &log = series_of(series);
            detail::check(length >= 0 && length <= static_cast<std::int64_t>(log.size()), "length " + std::to_string(length));
            log.resize(static_cast<std::size_t>(length));
            return 0;
        });
    }
};

// Loads the store. Not counted as a call.
inline Client connect() {
    std::ifstream in("quant_fixture.txt");
    std::stringstream ss;
    ss << in.rdbuf();
    return Client(ss.str(), "quant_state.txt");
}

}  // namespace quant
