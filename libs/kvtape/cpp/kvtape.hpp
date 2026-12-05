// kvtape: named append-only key-value tapes. See kvtape.md.
#pragma once

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace kvtape {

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

namespace detail {

inline constexpr std::int64_t kLimit = std::int64_t{1} << 53;

struct Record {
    std::string key;
    std::optional<std::int64_t> value;
};

inline bool valid_name(const std::string &s) {
    return !s.empty() && s.size() <= 16 &&
           std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

inline bool valid_key(const std::string &s) {
    return !s.empty() && s.size() <= 32 && std::all_of(s.begin(), s.end(), [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == ':' || c == '-';
           });
}

inline void check_key(const std::string &key) {
    if (!valid_key(key)) throw Invalid("bad key " + key);
}

inline std::unordered_map<std::string, std::int64_t> live(const std::vector<Record> &log) {
    std::unordered_map<std::string, std::int64_t> m;
    for (const auto &r : log) {
        if (r.value) m[r.key] = *r.value;
        else m.erase(r.key);
    }
    return m;
}

}  // namespace detail

class Client {
  private:
    std::map<std::string, std::vector<detail::Record>> tapes_;
    std::string save_;
    std::int64_t calls_ = 0;

    std::vector<detail::Record> &log(const std::string &tape) {
        if (!detail::valid_name(tape)) throw Invalid("bad tape name " + tape);
        auto it = tapes_.find(tape);
        if (it == tapes_.end()) throw NotFound("no tape " + tape);
        return it->second;
    }

    std::string dump() const {
        std::string out;
        for (const auto &[name, l] : tapes_) {
            out += "tape " + name + "\n";
            for (const auto &r : l) out += r.value ? "put " + r.key + " " + std::to_string(*r.value) + "\n" : "del " + r.key + "\n";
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

  public:
    Client(const std::string &text, std::string save) : save_(std::move(save)) {
        std::istringstream in(text);
        std::string line;
        std::vector<detail::Record> *cur = nullptr;
        while (std::getline(in, line)) {
            std::istringstream f(line);
            std::string op, a, b;
            f >> op >> a >> b;
            if (op == "tape") cur = &tapes_[a];
            else if (op == "put" && cur) cur->push_back({a, std::stoll(b)});
            else if (op == "del" && cur) cur->push_back({a, std::nullopt});
        }
    }

    // Creates an empty tape.
    void @@create(«const std::string &tape») {
        run([&] {
            if (!detail::valid_name(tape)) throw Invalid("bad tape name " + tape);
            if (tapes_.count(tape)) throw Conflict("tape " + tape + " exists");
            tapes_[tape];
            return 0;
        });
    }

    // Checks that a tape exists.
    void @@open(«const std::string &tape») {
        run([&] {
            log(tape);
            return 0;
        });
    }

    // Appends a put record and returns its offset.
    std::int64_t @@put(«const std::string &tape, const std::string &key, std::int64_t value») {
        return run([&] {
            detail::check_key(key);
            auto &l = log(tape);
            if (value <= -detail::kLimit || value >= detail::kLimit) throw Invalid("bad value " + std::to_string(value));
            l.push_back({key, value});
            return static_cast<std::int64_t>(l.size()) - 1;
        });
    }

    // Returns the value of a live key.
    std::int64_t @@get(«const std::string &tape, const std::string &key») {
        return run([&] {
            detail::check_key(key);
            auto m = detail::live(log(tape));
            auto it = m.find(key);
            if (it == m.end()) throw NotFound("no key " + key);
            return it->second;
        });
    }

    // Appends a delete record for a live key and returns its offset.
    std::int64_t @@remove(«const std::string &tape, const std::string &key») {
        return run([&] {
            detail::check_key(key);
            auto &l = log(tape);
            if (!detail::live(l).count(key)) throw NotFound("no key " + key);
            l.push_back({key, std::nullopt});
            return static_cast<std::int64_t>(l.size()) - 1;
        });
    }

    // Whether a key is live.
    bool @@contains(«const std::string &tape, const std::string &key») {
        return run([&] {
            detail::check_key(key);
            return detail::live(log(tape)).count(key) > 0;
        });
    }

    // The number of live keys.
    std::int64_t @@size(«const std::string &tape») {
        return run([&] { return static_cast<std::int64_t>(detail::live(log(tape)).size()); });
    }

    // The number of records in the log.
    std::int64_t @@records(«const std::string &tape») {
        return run([&] { return static_cast<std::int64_t>(log(tape).size()); });
    }

    // Up to limit live keys with the prefix that sort after `after`, ascending.
    std::vector<std::pair<std::string, std::int64_t>> @@scan(«const std::string &tape, const std::string &prefix, const std::string &after, std::int64_t limit») {
        return run([&] {
            auto &l = log(tape);
            if (limit < 1 || limit > 100) throw Invalid("bad limit " + std::to_string(limit));
            auto m = detail::live(l);
            std::vector<std::string> keys;
            for (const auto &kv : m)
                if (kv.first.compare(0, prefix.size(), prefix) == 0 && kv.first > after) keys.push_back(kv.first);
            std::sort(keys.begin(), keys.end());
            std::vector<std::pair<std::string, std::int64_t>> out;
            for (const auto &k : keys) {
                if (static_cast<std::int64_t>(out.size()) == limit) break;
                out.emplace_back(k, m[k]);
            }
            return out;
        });
    }

    // Rewrites the log as one put per live key; returns how many records were dropped.
    std::int64_t @@compact(«const std::string &tape») {
        return run([&] {
            auto &l = log(tape);
            auto m = detail::live(l);
            std::unordered_map<std::string, std::size_t> last;
            for (std::size_t i = 0; i < l.size(); i++)
                if (l[i].value) last[l[i].key] = i;
            std::vector<std::pair<std::size_t, std::string>> keep;
            for (const auto &kv : m) keep.emplace_back(last[kv.first], kv.first);
            std::sort(keep.begin(), keep.end());
            auto dropped = static_cast<std::int64_t>(l.size() - keep.size());
            std::vector<detail::Record> next;
            for (const auto &k : keep) next.push_back({k.second, m[k.second]});
            l = std::move(next);
            return dropped;
        });
    }

    // The current number of records, an offset for rewinding.
    std::int64_t @@mark(«const std::string &tape») {
        return run([&] { return static_cast<std::int64_t>(log(tape).size()); });
    }

    // Truncates the log to its first offset records.
    void @@rewind(«const std::string &tape, std::int64_t offset») {
        run([&] {
            auto &l = log(tape);
            if (offset < 0 || offset > static_cast<std::int64_t>(l.size())) throw Invalid("bad offset " + std::to_string(offset));
            l.resize(static_cast<std::size_t>(offset));
            return 0;
        });
    }

};

// Loads the store. Not counted as a call.
inline Client connect() {
    std::ifstream in("kvtape_fixture.txt");
    std::stringstream ss;
    ss << in.rdbuf();
    return Client(ss.str(), "kvtape_state.txt");
}

}  // namespace kvtape
