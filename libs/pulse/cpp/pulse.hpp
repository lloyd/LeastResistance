// pulse: event streams on a virtual clock. See pulse.md.
#pragma once

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace pulse {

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
struct Retryable : Error {
    using Error::Error;
};

// One emitted value.
struct Event {
    std::int64_t id = 0;
    std::int64_t tick = 0;
    std::int64_t value = 0;
};

// Handles one event and returns whether it handled it.
using Callback = std::function<bool(const Event &)>;

namespace detail {

inline constexpr std::int64_t kLim = 1000000000000;
inline constexpr std::size_t kMax = 100;

struct Stream {
    std::string kind;
    std::vector<std::string> parents;
    std::int64_t a = 0, b = 0, emitted = 0;
    // Window: c values seen, d their sum. Debounce: c due tick (0 = idle), d held value.
    std::int64_t c = 0, d = 0;
};

struct Entry {
    std::int64_t tick;
    std::string source;
    std::int64_t value;
};

struct Sub {
    std::string stream;
    Callback cb;
    std::vector<Event> pending, dead, backlog;
    std::int64_t stall = 0;
};

inline bool valid_name(const std::string &s) {
    return !s.empty() && s.size() <= 16 &&
           std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

inline void check_name(const std::string &name) {
    if (!valid_name(name)) throw Invalid("bad stream name " + name);
}

inline void check_value(std::int64_t v) {
    if (v < -kLim || v > kLim) throw Invalid("bad value " + std::to_string(v));
}

inline std::int64_t clamp(std::int64_t v) { return std::max(-kLim, std::min(kLim, v)); }

inline void insert(std::vector<Event> &list, const Event &ev) {
    auto it = std::find_if(list.begin(), list.end(), [&](const Event &e) { return e.id > ev.id; });
    list.insert(it, ev);
}

inline std::vector<Event> page(const std::vector<Event> &list, std::int64_t after, std::int64_t limit) {
    if (limit < 1 || limit > 100) throw Invalid("bad limit " + std::to_string(limit));
    std::vector<Event> out;
    for (const auto &e : list) {
        if (static_cast<std::int64_t>(out.size()) == limit) break;
        if (e.id > after) out.push_back(e);
    }
    return out;
}

}  // namespace detail

class Client {
  private:
    std::int64_t clock_ = 0, next_event_ = 1, next_sub_ = 1;
    std::map<std::string, detail::Stream> streams_;
    std::map<std::int64_t, detail::Sub> subs_;
    std::map<std::string, std::int64_t> jam_;
    std::vector<detail::Entry> schedule_;
    std::string save_;
    std::int64_t calls_ = 0;
    std::int64_t emits_ = 0;
    bool busy_ = false;

    std::string dump() const {
        std::ostringstream out;
        out << "clock " << clock_ << "\nnext_event " << next_event_ << "\nnext_sub " << next_sub_ << "\n";
        for (const auto &[name, s] : streams_) {
            out << "stream " << name << " " << s.kind << " " << s.emitted;
            if (s.kind == "map" || s.kind == "filter") out << " " << s.parents[0] << " " << s.a << " " << s.b;
            else if (s.kind == "window" || s.kind == "debounce") out << " " << s.parents[0] << " " << s.a << " " << s.c << " " << s.d;
            else if (s.kind == "merge") out << " " << s.parents[0] << " " << s.parents[1];
            out << "\n";
        }
        for (const auto &[name, n] : jam_)
            if (n > 0) out << "jam " << name << " " << n << "\n";
        for (const auto &e : schedule_) out << "at " << e.tick << " " << e.source << " " << e.value << "\n";
        for (const auto &[id, s] : subs_) {
            out << "sub " << id << " " << s.stream << "\n";
            if (s.stall > 0) out << "stall " << id << " " << s.stall << "\n";
            const std::pair<const char *, const std::vector<Event> *> lists[] = {
                {"pending", &s.pending}, {"dead", &s.dead}, {"backlog", &s.backlog}};
            for (const auto &[k, list] : lists)
                for (const auto &e : *list) out << k << " " << id << " " << e.id << " " << e.tick << " " << e.value << "\n";
        }
        return out.str();
    }

    void save() const {
        if (!save_.empty() && !busy_) std::ofstream(save_) << dump() << "calls " << calls_ << "\n";
    }

    template <class F>
    auto run(F f) {
        calls_++;
        try {
            if (busy_) throw Conflict("called from inside a callback");
            auto r = f();
            save();
            return r;
        } catch (...) {
            save();
            throw;
        }
    }

    detail::Stream &stream(const std::string &name) {
        detail::check_name(name);
        auto it = streams_.find(name);
        if (it == streams_.end()) throw NotFound("no stream " + name);
        return it->second;
    }

    void source(const std::string &name) {
        if (stream(name).kind != "source") throw Invalid(name + " is not a source");
    }

    detail::Sub &sub(std::int64_t id) {
        auto it = subs_.find(id);
        if (it == subs_.end()) throw NotFound("no subscription " + std::to_string(id));
        return it->second;
    }

    bool call_back(detail::Sub &s, const Event &ev) {
        busy_ = true;
        bool ok = false;
        try {
            ok = s.cb(ev);
        } catch (...) {
            busy_ = false;
            throw;
        }
        busy_ = false;
        detail::insert(ok ? s.pending : s.dead, ev);
        return ok;
    }

    std::vector<std::string> children(const std::string &name) const {
        std::vector<std::string> out;
        for (const auto &[n, s] : streams_)
            if (std::find(s.parents.begin(), s.parents.end(), name) != s.parents.end()) out.push_back(n);
        return out;
    }

    void emit(const std::string &name, std::int64_t value) {
        const Event ev{next_event_, clock_, value};
        next_event_++;
        emits_++;
        streams_[name].emitted++;
        for (auto &[id, s] : subs_) {
            if (s.stream != name) continue;
            if (!s.cb) s.backlog.push_back(ev);
            else call_back(s, ev);
        }
        for (const auto &child : children(name)) feed(child, value);
    }

    void feed(const std::string &name, std::int64_t v) {
        auto &s = streams_[name];
        if (s.kind == "map") {
            emit(name, detail::clamp(v * s.a + s.b));
        } else if (s.kind == "filter") {
            if (((v % s.a) + s.a) % s.a == s.b) emit(name, v);
        } else if (s.kind == "window") {
            s.c++;
            s.d += v;
            if (s.c == s.a) {
                const auto total = detail::clamp(s.d);
                s.c = 0;
                s.d = 0;
                emit(name, total);
            }
        } else if (s.kind == "debounce") {
            s.c = clock_ + s.a;
            s.d = v;
        } else {
            emit(name, v);
        }
    }

    bool due(std::int64_t &t) const {
        bool found = false;
        for (const auto &[n, s] : streams_) {
            if (s.kind == "debounce" && s.c > 0 && (!found || s.c < t)) {
                t = s.c;
                found = true;
            }
        }
        if (!schedule_.empty() && (!found || schedule_.front().tick < t)) {
            t = schedule_.front().tick;
            found = true;
        }
        return found;
    }

    std::int64_t run_to(std::int64_t target) {
        emits_ = 0;
        std::int64_t t = 0;
        while (due(t) && t <= target) {
            clock_ = t;
            std::vector<std::string> names;
            for (const auto &[n, s] : streams_)
                if (s.kind == "debounce") names.push_back(n);
            for (const auto &n : names) {
                auto &s = streams_[n];
                if (s.c == t) {
                    const auto v = s.d;
                    s.c = 0;
                    s.d = 0;
                    emit(n, v);
                }
            }
            while (!schedule_.empty() && schedule_.front().tick == t) {
                const auto e = schedule_.front();
                schedule_.erase(schedule_.begin());
                emit(e.source, e.value);
            }
        }
        clock_ = target;
        return emits_;
    }

    template <class Check>
    int derive(const std::string &name, const std::vector<std::string> &parents, const std::string &kind, Check check,
               std::int64_t a, std::int64_t b) {
        detail::check_name(name);
        for (const auto &p : parents) detail::check_name(p);
        for (const auto &p : parents) stream(p);
        if (streams_.count(name)) throw Conflict("stream " + name + " exists");
        check();
        if (streams_.size() >= detail::kMax) throw Conflict("too many streams");
        detail::Stream s;
        s.kind = kind;
        s.parents = parents;
        s.a = a;
        s.b = b;
        streams_[name] = s;
        return 0;
    }

    std::int64_t drain(detail::Sub &s, const std::vector<Event> &events) {
        std::int64_t n = 0;
        for (const auto &ev : events)
            if (call_back(s, ev)) n++;
        return n;
    }

  public:
    Client(const std::string &text, std::string save) : save_(std::move(save)) {
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream ls(line);
            std::vector<std::string> f;
            for (std::string w; ls >> w;) f.push_back(w);
            if (f.empty()) continue;
            auto n = [&](std::size_t i) { return static_cast<std::int64_t>(i < f.size() ? std::stoll(f[i]) : 0LL); };
            const auto &k = f[0];
            if (k == "clock") clock_ = n(1);
            else if (k == "next_event") next_event_ = n(1);
            else if (k == "next_sub") next_sub_ = n(1);
            else if (k == "stream") {
                detail::Stream s;
                s.kind = f[2];
                s.emitted = n(3);
                if (s.kind == "merge") s.parents = {f[4], f[5]};
                else if (s.kind != "source") {
                    s.parents = {f[4]};
                    s.a = n(5);
                    if (s.kind == "map" || s.kind == "filter") s.b = n(6);
                    else {
                        s.c = n(6);
                        s.d = n(7);
                    }
                }
                streams_[f[1]] = s;
            } else if (k == "at") schedule_.push_back({n(1), f[2], n(3)});
            else if (k == "jam") jam_[f[1]] = n(2);
            else if (k == "sub") subs_[n(1)].stream = f[2];
            else if (k == "stall") subs_[n(1)].stall = n(2);
            else if (k == "pending") subs_[n(1)].pending.push_back({n(2), n(3), n(4)});
            else if (k == "dead") subs_[n(1)].dead.push_back({n(2), n(3), n(4)});
            else if (k == "backlog") subs_[n(1)].backlog.push_back({n(2), n(3), n(4)});
        }
        std::stable_sort(schedule_.begin(), schedule_.end(), [](const detail::Entry &x, const detail::Entry &y) {
            return x.tick != y.tick ? x.tick < y.tick : x.source < y.source;
        });
        auto by_id = [](const Event &x, const Event &y) { return x.id < y.id; };
        for (auto &[id, s] : subs_) {
            std::sort(s.pending.begin(), s.pending.end(), by_id);
            std::sort(s.dead.begin(), s.dead.end(), by_id);
            std::sort(s.backlog.begin(), s.backlog.end(), by_id);
        }
    }

    // The current tick.
    std::int64_t @@pu_now() {
        return run([&] { return clock_; });
    }

    // Advances the clock by ticks; returns how many events were emitted.
    std::int64_t @@pu_advance(«std::int64_t ticks») {
        return run([&] {
            if (ticks < 0 || ticks > detail::kLim - clock_) throw Invalid("bad ticks " + std::to_string(ticks));
            return run_to(clock_ + ticks);
        });
    }

    // Advances the clock to tick; returns how many events were emitted.
    std::int64_t @@pu_advance_to(«std::int64_t tick») {
        return run([&] {
            if (tick < clock_ || tick > detail::kLim) throw Invalid("bad tick " + std::to_string(tick));
            return run_to(tick);
        });
    }

    // The earliest tick at which something is due.
    std::int64_t @@pu_next_due() {
        return run([&] {
            std::int64_t t = 0;
            if (!due(t)) throw NotFound("nothing is due");
            return t;
        });
    }

    // Creates a source.
    void @@pu_open_source(«const std::string &name») {
        run([&] {
            detail::check_name(name);
            if (streams_.count(name)) throw Conflict("stream " + name + " exists");
            if (streams_.size() >= detail::kMax) throw Conflict("too many streams");
            detail::Stream s;
            s.kind = "source";
            streams_[name] = s;
            return 0;
        });
    }

    // Emits a value on a source now; returns the event's id.
    std::int64_t @@pu_publish(«const std::string &source, std::int64_t value») {
        return run([&] {
            this->source(source);
            detail::check_value(value);
            auto it = jam_.find(source);
            if (it != jam_.end() && it->second > 0) {
                it->second--;
                throw Retryable("source " + source + " is jammed");
            }
            const auto id = next_event_;
            emit(source, value);
            return id;
        });
    }

    // Schedules a value on a source at a later tick.
    void @@pu_schedule(«const std::string &source, std::int64_t tick, std::int64_t value») {
        run([&] {
            this->source(source);
            if (tick <= clock_ || tick > detail::kLim) throw Invalid("bad tick " + std::to_string(tick));
            detail::check_value(value);
            auto it = std::find_if(schedule_.begin(), schedule_.end(), [&](const detail::Entry &e) {
                return e.tick > tick || (e.tick == tick && e.source > source);
            });
            schedule_.insert(it, {tick, source, value});
            return 0;
        });
    }

    // A source's scheduled values in firing order, as (tick, value) pairs.
    std::vector<std::pair<std::int64_t, std::int64_t>> @@pu_scheduled(«const std::string &source, std::int64_t start, std::int64_t limit») {
        return run([&] {
            this->source(source);
            if (start < 0) throw Invalid("bad start " + std::to_string(start));
            if (limit < 1 || limit > 100) throw Invalid("bad limit " + std::to_string(limit));
            std::vector<std::pair<std::int64_t, std::int64_t>> out;
            std::int64_t seen = 0;
            for (const auto &e : schedule_) {
                if (e.source != source) continue;
                if (++seen > start && static_cast<std::int64_t>(out.size()) < limit) out.emplace_back(e.tick, e.value);
            }
            return out;
        });
    }

    // Removes a source's values scheduled for a tick; returns how many.
    std::int64_t @@pu_cancel_scheduled(«const std::string &source, std::int64_t tick») {
        return run([&] {
            this->source(source);
            const auto before = schedule_.size();
            schedule_.erase(std::remove_if(schedule_.begin(), schedule_.end(),
                                           [&](const detail::Entry &e) { return e.source == source && e.tick == tick; }),
                            schedule_.end());
            return static_cast<std::int64_t>(before - schedule_.size());
        });
    }

    // Creates a stream of value * factor + offset.
    void @@pu_map(«const std::string &name, const std::string &parent, std::int64_t factor, std::int64_t offset») {
        run([&] {
            return derive(name, {parent}, "map", [&] {
                if (factor < -1000 || factor > 1000) throw Invalid("bad factor " + std::to_string(factor));
                detail::check_value(offset);
            }, factor, offset);
        });
    }

    // Creates a stream of the values with a given remainder.
    void @@pu_filter(«const std::string &name, const std::string &parent, std::int64_t modulus, std::int64_t remainder») {
        run([&] {
            return derive(name, {parent}, "filter", [&] {
                if (modulus < 1 || modulus > 1000) throw Invalid("bad modulus " + std::to_string(modulus));
                if (remainder < 0 || remainder >= modulus) throw Invalid("bad remainder " + std::to_string(remainder));
            }, modulus, remainder);
        });
    }

    // Creates a stream of sums of size values.
    void @@pu_window(«const std::string &name, const std::string &parent, std::int64_t size») {
        run([&] {
            return derive(name, {parent}, "window", [&] {
                if (size < 1 || size > 100) throw Invalid("bad size " + std::to_string(size));
            }, size, 0);
        });
    }

    // Creates a stream that emits a value after quiet ticks without another.
    void @@pu_debounce(«const std::string &name, const std::string &parent, std::int64_t quiet») {
        run([&] {
            return derive(name, {parent}, "debounce", [&] {
                if (quiet < 1 || quiet > 1000) throw Invalid("bad quiet " + std::to_string(quiet));
            }, quiet, 0);
        });
    }

    // Creates a stream of every value of two parents.
    void @@pu_merge(«const std::string &name, const std::string &left, const std::string &right») {
        run([&] {
            return derive(name, {left, right}, "merge", [&] {
                if (left == right) throw Invalid("a merge needs two different parents");
            }, 0, 0);
        });
    }

    // Every stream's name, ascending.
    std::vector<std::string> @@pu_streams() {
        return run([&] {
            std::vector<std::string> out;
            for (const auto &kv : streams_) out.push_back(kv.first);
            return out;
        });
    }

    // A stream's kind.
    std::string @@pu_kind(«const std::string &name») {
        return run([&] { return stream(name).kind; });
    }

    // The streams a stream is derived from.
    std::vector<std::string> @@pu_parents(«const std::string &name») {
        return run([&] { return stream(name).parents; });
    }

    // The streams derived directly from a stream, ascending.
    std::vector<std::string> @@pu_children(«const std::string &name») {
        return run([&] {
            stream(name);
            return children(name);
        });
    }

    // How many events a stream has emitted.
    std::int64_t @@pu_emitted(«const std::string &name») {
        return run([&] { return stream(name).emitted; });
    }

    // Deletes a stream with its scheduled values.
    void @@pu_drop_stream(«const std::string &name») {
        run([&] {
            stream(name);
            if (!children(name).empty()) throw Conflict("streams are derived from " + name);
            for (const auto &kv : subs_)
                if (kv.second.stream == name) throw Conflict(name + " has subscriptions");
            streams_.erase(name);
            jam_.erase(name);
            schedule_.erase(std::remove_if(schedule_.begin(), schedule_.end(),
                                           [&](const detail::Entry &e) { return e.source == name; }),
                            schedule_.end());
            return 0;
        });
    }

    // Subscribes a callback to a stream; returns the subscription's id.
    std::int64_t @@pu_subscribe(«const std::string &name, Callback callback») {
        return run([&] {
            stream(name);
            if (subs_.size() >= detail::kMax) throw Conflict("too many subscriptions");
            const auto id = next_sub_++;
            auto &s = subs_[id];
            s.stream = name;
            s.cb = callback;
            return id;
        });
    }

    // Deletes a subscription that holds no events.
    void @@pu_unsubscribe(«std::int64_t id») {
        run([&] {
            auto &s = sub(id);
            if (!s.pending.empty() || !s.dead.empty() || !s.backlog.empty())
                throw Conflict("subscription " + std::to_string(id) + " still holds events");
            subs_.erase(id);
            return 0;
        });
    }

    // Attaches a callback and delivers the backlog to it; returns how many it handled.
    std::int64_t @@pu_attach(«std::int64_t id, Callback callback») {
        return run([&] {
            auto &s = sub(id);
            if (s.cb) throw Conflict("subscription " + std::to_string(id) + " is attached");
            s.cb = callback;
            return drain(s, std::exchange(s.backlog, {}));
        });
    }

    // Detaches a subscription's callback.
    void @@pu_detach(«std::int64_t id») {
        run([&] {
            auto &s = sub(id);
            if (!s.cb) throw Conflict("subscription " + std::to_string(id) + " is detached");
            s.cb = nullptr;
            return 0;
        });
    }

    // Every subscription's id, ascending.
    std::vector<std::int64_t> @@pu_subscriptions() {
        return run([&] {
            std::vector<std::int64_t> out;
            for (const auto &kv : subs_) out.push_back(kv.first);
            return out;
        });
    }

    // The name of the stream a subscription is on.
    std::string @@pu_target(«std::int64_t id») {
        return run([&] { return sub(id).stream; });
    }

    // Whether a callback is attached.
    bool @@pu_attached(«std::int64_t id») {
        return run([&] { return static_cast<bool>(sub(id).cb); });
    }

    // Pending events with an id after `after`, ascending, at most limit.
    std::vector<Event> @@pu_pending(«std::int64_t id, std::int64_t after, std::int64_t limit») {
        return run([&] { return detail::page(sub(id).pending, after, limit); });
    }

    // Acknowledges the pending events with an id up to through; returns how many.
    std::int64_t @@pu_ack(«std::int64_t id, std::int64_t through») {
        return run([&] {
            auto &p = sub(id).pending;
            const auto before = p.size();
            p.erase(std::remove_if(p.begin(), p.end(), [&](const Event &e) { return e.id <= through; }), p.end());
            return static_cast<std::int64_t>(before - p.size());
        });
    }

    // Moves one pending event to the dead letters.
    void @@pu_nack(«std::int64_t id, std::int64_t event») {
        run([&] {
            auto &s = sub(id);
            auto it = std::find_if(s.pending.begin(), s.pending.end(), [&](const Event &e) { return e.id == event; });
            if (it == s.pending.end()) throw NotFound("event " + std::to_string(event) + " is not pending");
            const Event ev = *it;
            s.pending.erase(it);
            detail::insert(s.dead, ev);
            return 0;
        });
    }

    // Dead letters with an id after `after`, ascending, at most limit.
    std::vector<Event> @@pu_dead_letters(«std::int64_t id, std::int64_t after, std::int64_t limit») {
        return run([&] { return detail::page(sub(id).dead, after, limit); });
    }

    // Hands the dead letters to the callback again; returns how many it handled.
    std::int64_t @@pu_redrive(«std::int64_t id») {
        return run([&] {
            auto &s = sub(id);
            if (!s.cb) throw Conflict("subscription " + std::to_string(id) + " is detached");
            if (s.stall > 0) {
                s.stall--;
                throw Retryable("subscription " + std::to_string(id) + " is stalled");
            }
            return drain(s, std::exchange(s.dead, {}));
        });
    }

    // Discards the dead letters; returns how many.
    std::int64_t @@pu_purge(«std::int64_t id») {
        return run([&] { return static_cast<std::int64_t>(std::exchange(sub(id).dead, {}).size()); });
    }

    // Backlog events with an id after `after`, ascending, at most limit.
    std::vector<Event> @@pu_backlog(«std::int64_t id, std::int64_t after, std::int64_t limit») {
        return run([&] { return detail::page(sub(id).backlog, after, limit); });
    }

    // Discards the backlog; returns how many events it held.
    std::int64_t @@pu_skip_backlog(«std::int64_t id») {
        return run([&] { return static_cast<std::int64_t>(std::exchange(sub(id).backlog, {}).size()); });
    }
};

// Loads the store. Not counted as a call.
inline Client connect() {
    std::ifstream in("pulse_fixture.txt");
    std::stringstream ss;
    ss << in.rdbuf();
    return Client(ss.str(), "pulse_state.txt");
}

}  // namespace pulse
