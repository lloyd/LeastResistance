// liftlog: the client for a workout-logging site. See liftlog.md.
#pragma once

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace liftlog {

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
struct Unauthorized : Error {
    using Error::Error;
};
struct Expired : Error {
    using Error::Error;
};
struct RateLimited : Error {
    using Error::Error;
};
struct Retryable : Error {
    using Error::Error;
};
struct Failed : Error {
    using Error::Error;
};

// One page of a list and the cursor of the next, empty after the last.
template <class T>
using Page = std::pair<std::vector<T>, std::string>;

struct Athlete {
    std::int64_t id = 0;
    std::string handle;
    std::string name;
    bool hidden = false;
};

struct Stats {
    std::int64_t workouts = 0;
    std::int64_t sets = 0;
    std::int64_t volume = 0;
    std::int64_t records = 0;
};

struct Exercise {
    std::int64_t id = 0;
    std::string name;
    std::string group;
};

// A workout; sets counts its sets and key is empty when it has none.
struct Workout {
    std::int64_t id = 0;
    std::int64_t athlete = 0;
    std::int64_t day = 0;
    std::string title;
    std::string key;
    std::int64_t sets = 0;
};

struct Set {
    std::int64_t id = 0;
    std::int64_t workout = 0;
    std::int64_t exercise = 0;
    std::int64_t grams = 0;
    std::int64_t reps = 0;
};

struct Record {
    std::int64_t id = 0;
    std::int64_t athlete = 0;
    std::int64_t exercise = 0;
    std::int64_t grams = 0;
    std::int64_t reps = 0;
    std::int64_t day = 0;
    std::int64_t workout = 0;
};

// A club; members counts them.
struct Club {
    std::int64_t id = 0;
    std::string name;
    std::int64_t owner = 0;
    bool open = false;
    std::int64_t members = 0;
};

struct Member {
    std::int64_t athlete = 0;
    std::string role;
    std::int64_t since = 0;
};

struct Comment {
    std::int64_t id = 0;
    std::int64_t author = 0;
    std::string kind;
    std::int64_t target = 0;
    std::int64_t day = 0;
    std::string text;
};

// An upload; lines counts the lines waiting to be committed.
struct Upload {
    std::int64_t id = 0;
    std::int64_t day = 0;
    std::string title;
    std::string key;
    std::string state;
    std::int64_t workout = 0;
    std::int64_t lines = 0;
};

namespace detail {

inline constexpr std::int64_t kMaxDay = 100000;
inline constexpr std::int64_t kMaxGrams = 1000000;
inline constexpr std::int64_t kMaxReps = 1000;
inline constexpr std::int64_t kMaxWait = 10000;
inline constexpr std::int64_t kPageMax = 50;
inline constexpr std::size_t kBatchMax = 50;
inline constexpr std::size_t kSetBatchMax = 20;
inline constexpr std::size_t kSetsMax = 50;
inline constexpr std::size_t kTagsMax = 8;
inline constexpr std::size_t kTextMax = 140;

struct AthleteRow {
    std::string handle, password, name;
    bool hidden = false;
};

struct WorkoutRow {
    std::int64_t athlete = 0, day = 0;
    std::string title, key;
};

struct ClubRow {
    std::string name;
    std::int64_t owner = 0;
    bool open = false;
};

struct UploadRow {
    std::int64_t athlete = 0, day = 0;
    std::string title, key, state;
    std::int64_t workout = 0;
    std::vector<std::tuple<std::int64_t, std::int64_t, std::int64_t>> lines;
};

inline bool is_slug_char(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; }

inline void check_slug(const std::string &s) {
    if (s.empty() || s.size() > 24 || !std::all_of(s.begin(), s.end(), is_slug_char)) throw Invalid("bad name " + s);
}

inline void check_word(const std::string &s) {
    auto ok = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == ':' || c == '-';
    };
    if (s.empty() || s.size() > 32 || !std::all_of(s.begin(), s.end(), ok)) throw Invalid("bad word " + s);
}

inline void check_text(const std::string &s) {
    bool ok = !s.empty() && s.size() <= kTextMax && s.front() != ' ' && s.back() != ' ' &&
              std::all_of(s.begin(), s.end(), [](char c) { return c >= ' ' && c <= '~'; });
    if (!ok) throw Invalid("bad text");
}

inline void check_range(std::int64_t v, std::int64_t lo, std::int64_t hi, const char *what) {
    if (v < lo || v > hi) throw Invalid(std::string("bad ") + what + " " + std::to_string(v));
}

inline void check_day(std::int64_t d) { check_range(d, 0, kMaxDay, "day"); }

inline void check_load(std::int64_t grams, std::int64_t reps) {
    check_range(grams, 0, kMaxGrams, "grams");
    check_range(reps, 1, kMaxReps, "reps");
}

inline void check_kind(const std::string &kind) {
    if (kind != "workout" && kind != "record" && kind != "club") throw Invalid("bad kind " + kind);
}

// The offset a cursor stands for, after checking it and the page size.
inline std::size_t cursor_offset(const std::string &cursor, std::int64_t limit) {
    check_range(limit, 1, kPageMax, "limit");
    if (cursor.empty()) return 0;
    bool ok = cursor.size() >= 2 && cursor.size() <= 10 && cursor[0] == 'c' && cursor[1] != '0' &&
              std::all_of(cursor.begin() + 1, cursor.end(), [](char c) { return c >= '0' && c <= '9'; });
    if (!ok) throw Invalid("bad cursor " + cursor);
    return static_cast<std::size_t>(std::stoll(cursor.substr(1)));
}

template <class T>
Page<T> slice(const std::vector<T> &items, std::size_t off, std::int64_t limit) {
    std::size_t end = off + static_cast<std::size_t>(limit);
    Page<T> out;
    for (std::size_t i = off; i < end && i < items.size(); i++) out.first.push_back(items[i]);
    if (end < items.size()) out.second = "c" + std::to_string(end);
    return out;
}

inline std::vector<std::int64_t> id_list(const std::vector<std::int64_t> &ids, std::size_t most) {
    if (ids.empty() || ids.size() > most) throw Invalid("bad id list");
    std::set<std::int64_t> s(ids.begin(), ids.end());
    return {s.begin(), s.end()};
}

template <class T>
T &lookup(std::map<std::int64_t, T> &m, std::int64_t id, const char *what) {
    auto it = m.find(id);
    if (it == m.end()) throw NotFound(std::string("no ") + what + " " + std::to_string(id));
    return it->second;
}

inline std::int64_t atoi(const std::string &s) {
    std::size_t start = !s.empty() && s[0] == '-' ? 1 : 0;
    if (s.size() == start || !std::all_of(s.begin() + static_cast<std::ptrdiff_t>(start), s.end(), [](char c) { return c >= '0' && c <= '9'; }))
        return 0;
    return std::stoll(s);
}

inline std::vector<std::string> split(const std::string &line) {
    std::vector<std::string> out;
    std::size_t start = 0;
    for (;;) {
        std::size_t sp = line.find(' ', start);
        out.push_back(line.substr(start, sp == std::string::npos ? std::string::npos : sp - start));
        if (sp == std::string::npos) return out;
        start = sp + 1;
    }
}

inline std::string or_dash(const std::string &s) { return s.empty() ? "-" : s; }
inline std::string no_dash(const std::string &s) { return s == "-" ? "" : s; }

}  // namespace detail

class Client {
  private:
    std::map<std::int64_t, detail::AthleteRow> athletes_;
    std::map<std::int64_t, Exercise> exercises_;
    std::map<std::int64_t, detail::WorkoutRow> workouts_;
    std::map<std::int64_t, Set> sets_;
    std::map<std::int64_t, Record> records_;
    std::map<std::int64_t, detail::ClubRow> clubs_;
    std::map<std::int64_t, Comment> comments_;
    std::map<std::int64_t, detail::UploadRow> uploads_;
    std::set<std::pair<std::int64_t, std::string>> tags_;
    std::map<std::pair<std::int64_t, std::int64_t>, Member> members_;
    std::set<std::pair<std::int64_t, std::int64_t>> invites_;
    std::set<std::pair<std::int64_t, std::int64_t>> follows_;
    std::int64_t today_ = 0;
    std::int64_t most_ = 0;
    std::int64_t per_ = 0;
    std::int64_t ttl_ = 0;
    std::map<std::string, std::string> faults_;
    std::int64_t next_id_ = 0;
    std::map<std::string, std::pair<std::int64_t, std::int64_t>> sessions_;
    std::int64_t logins_ = 0;
    std::int64_t clock_ = 0;
    std::int64_t window_ = -1;
    std::int64_t used_ = 0;
    std::map<std::string, std::int64_t> tally_;
    std::string save_;
    std::int64_t calls_ = 0;

    std::string dump() const {
        std::ostringstream out;
        for (const auto &[id, a] : athletes_) out << "athlete " << id << " " << a.handle << " " << a.password << " " << a.name << " " << (a.hidden ? 1 : 0) << "\n";
        for (const auto &[id, e] : exercises_) out << "exercise " << id << " " << e.name << " " << e.group << "\n";
        for (const auto &[id, w] : workouts_) out << "workout " << id << " " << w.athlete << " " << w.day << " " << w.title << " " << detail::or_dash(w.key) << "\n";
        for (const auto &[id, s] : sets_) out << "set " << id << " " << s.workout << " " << s.exercise << " " << s.grams << " " << s.reps << "\n";
        for (const auto &[w, t] : tags_) out << "tag " << w << " " << t << "\n";
        for (const auto &[id, r] : records_)
            out << "record " << id << " " << r.athlete << " " << r.exercise << " " << r.grams << " " << r.reps << " " << r.day << " " << r.workout << "\n";
        for (const auto &[id, k] : clubs_) out << "club " << id << " " << k.name << " " << k.owner << " " << (k.open ? 1 : 0) << "\n";
        for (const auto &[key, m] : members_) out << "member " << key.first << " " << key.second << " " << m.role << " " << m.since << "\n";
        for (const auto &[c, a] : invites_) out << "invite " << c << " " << a << "\n";
        for (const auto &[a, b] : follows_) out << "follow " << a << " " << b << "\n";
        for (const auto &[id, k] : comments_) out << "comment " << id << " " << k.author << " " << k.kind << " " << k.target << " " << k.day << " " << k.text << "\n";
        for (const auto &[id, u] : uploads_) {
            out << "upload " << id << " " << u.athlete << " " << u.day << " " << u.title << " " << detail::or_dash(u.key) << " " << u.state << " " << u.workout << "\n";
            for (const auto &[e, g, r] : u.lines) out << "line " << id << " " << e << " " << g << " " << r << "\n";
        }
        return out.str();
    }

    void save() const {
        if (!save_.empty()) std::ofstream(save_) << dump() << "calls " << calls_ << "\n";
    }

    struct Saver {
        const Client *c;
        explicit Saver(const Client *client) : c(client) {}
        Saver(const Saver &) = delete;
        Saver &operator=(const Saver &) = delete;
        ~Saver() { c->save(); }
    };

    template <class F>
    auto open_call(F f) {
        calls_++;
        clock_++;
        Saver s{this};
        return f();
    }

    // Counts the call, ticks the clock, checks the session and, for a
    // metered function, the rate limit, then runs f with the athlete id.
    template <class F>
    auto run(const std::string &token, bool metered, F f) {
        calls_++;
        clock_++;
        Saver s{this};
        std::int64_t me = session(token);
        if (metered) meter();
        return f(me);
    }

    std::int64_t session(const std::string &token) {
        auto it = sessions_.find(token);
        if (it == sessions_.end()) throw Unauthorized("no such session");
        if (ttl_ > 0 && it->second.second >= ttl_) {
            sessions_.erase(it);
            throw Expired("session expired");
        }
        it->second.second++;
        return it->second.first;
    }

    std::int64_t window_of() const {
        std::int64_t t = clock_ - 1;
        return t >= 0 ? t / per_ : -((-t + per_ - 1) / per_);
    }

    void meter() {
        if (most_ == 0) return;
        std::int64_t w = window_of();
        if (w != window_) {
            window_ = w;
            used_ = 0;
        }
        if (used_ >= most_) throw RateLimited("rate limited");
        used_++;
    }

    std::string fault(const std::string &op) {
        std::int64_t n = ++tally_[op];
        auto it = faults_.find(op + " " + std::to_string(n));
        return it == faults_.end() ? "" : it->second;
    }

    std::int64_t new_id() { return next_id_++; }

    detail::AthleteRow &athlete(std::int64_t id) { return detail::lookup(athletes_, id, "athlete"); }
    detail::WorkoutRow &workout(std::int64_t id) { return detail::lookup(workouts_, id, "workout"); }
    detail::ClubRow &club(std::int64_t id) { return detail::lookup(clubs_, id, "club"); }
    Exercise &exercise(std::int64_t id) { return detail::lookup(exercises_, id, "exercise"); }

    bool can_see(std::int64_t me, std::int64_t a) const {
        return a == me || !athletes_.at(a).hidden || follows_.count({a, me}) > 0;
    }

    void see(std::int64_t me, std::int64_t a) const {
        if (!can_see(me, a)) throw Denied("hidden athlete");
    }

    static void own(std::int64_t me, std::int64_t a) {
        if (a != me) throw Denied("not yours");
    }

    std::string role(std::int64_t club, std::int64_t a) const {
        auto it = members_.find({club, a});
        return it == members_.end() ? "" : it->second.role;
    }

    bool is_admin(std::int64_t club, std::int64_t a) const {
        auto r = role(club, a);
        return r == "owner" || r == "admin";
    }

    // The athlete whose visibility guards a comment target, or 0 for a club.
    std::int64_t target_owner(const std::string &kind, std::int64_t target) {
        if (kind == "workout") return workout(target).athlete;
        if (kind == "record") return detail::lookup(records_, target, "record").athlete;
        club(target);
        return 0;
    }

    void see_target(std::int64_t me, const std::string &kind, std::int64_t target) {
        std::int64_t owner = target_owner(kind, target);
        if (owner != 0) see(me, owner);
    }

    std::vector<Set> sets_of(std::int64_t w) const {
        std::vector<Set> out;
        for (const auto &[id, s] : sets_)
            if (s.workout == w) out.push_back(s);
        return out;
    }

    static Athlete athlete_view(std::int64_t id, const detail::AthleteRow &a) { return {id, a.handle, a.name, a.hidden}; }

    std::vector<Workout> workout_views(const std::vector<std::int64_t> &ids) const {
        std::map<std::int64_t, std::int64_t> counts;
        for (const auto &[id, s] : sets_) counts[s.workout]++;
        std::vector<Workout> out;
        for (auto id : ids) {
            const auto &w = workouts_.at(id);
            auto it = counts.find(id);
            out.push_back({id, w.athlete, w.day, w.title, w.key, it == counts.end() ? 0 : it->second});
        }
        return out;
    }

    Club club_view(std::int64_t id) const {
        const auto &k = clubs_.at(id);
        std::int64_t n = 0;
        for (const auto &[key, m] : members_)
            if (key.first == id) n++;
        return {id, k.name, k.owner, k.open, n};
    }

    static Upload upload_view(std::int64_t id, const detail::UploadRow &u) {
        return {id, u.day, u.title, u.key, u.state, u.workout, static_cast<std::int64_t>(u.lines.size())};
    }

    // Raises the athlete's record for the exercise if the set beats it.
    void bump(std::int64_t a, std::int64_t exercise, std::int64_t grams, std::int64_t reps, std::int64_t day, std::int64_t w) {
        for (auto &[id, r] : records_) {
            if (r.athlete == a && r.exercise == exercise) {
                if (grams > r.grams || (grams == r.grams && reps > r.reps)) {
                    r.grams = grams;
                    r.reps = reps;
                    r.day = day;
                    r.workout = w;
                }
                return;
            }
        }
        std::int64_t id = new_id();
        records_[id] = {id, a, exercise, grams, reps, day, w};
    }

    std::int64_t add_set(std::int64_t w, std::int64_t exercise, std::int64_t grams, std::int64_t reps) {
        std::int64_t id = new_id();
        sets_[id] = {id, w, exercise, grams, reps};
        const auto &row = workouts_.at(w);
        bump(row.athlete, exercise, grams, reps, row.day, w);
        return id;
    }

    std::int64_t make_workout(std::int64_t a, std::int64_t day, const std::string &title, const std::string &key) {
        std::int64_t id = new_id();
        workouts_[id] = {a, day, title, key};
        return id;
    }

    std::int64_t find_athlete(const std::string &handle) const {
        for (const auto &[id, a] : athletes_)
            if (a.handle == handle) return id;
        return 0;
    }

    std::int64_t club_id_by_name(const std::string &name) const {
        for (const auto &[id, k] : clubs_)
            if (k.name == name) return id;
        return 0;
    }

    detail::UploadRow &upload(std::int64_t me, std::int64_t id) {
        auto &u = detail::lookup(uploads_, id, "upload");
        own(me, u.athlete);
        return u;
    }

    detail::WorkoutRow &own_workout(std::int64_t me, std::int64_t id) {
        auto &w = workout(id);
        own(me, w.athlete);
        return w;
    }

    Page<Record> record_page(std::int64_t a, std::int64_t from, std::size_t off, std::int64_t limit) const {
        std::vector<Record> rs;
        for (const auto &[id, r] : records_)
            if (r.athlete == a && r.day >= from) rs.push_back(r);
        std::sort(rs.begin(), rs.end(), [](const Record &x, const Record &y) { return x.exercise < y.exercise; });
        return detail::slice(rs, off, limit);
    }

    Page<std::int64_t> follow_ids(std::int64_t a, bool followers, const std::string &cursor, std::int64_t limit) {
        auto off = detail::cursor_offset(cursor, limit);
        athlete(a);
        std::vector<std::int64_t> ids;
        for (const auto &[x, y] : follows_) {
            if (followers && y == a) ids.push_back(x);
            if (!followers && x == a) ids.push_back(y);
        }
        return detail::slice(ids, off, limit);
    }

    void parse(const std::string &text) {
        std::istringstream in(text);
        std::string line;
        std::int64_t ids = 0;
        while (std::getline(in, line)) {
            auto f = detail::split(line);
            std::vector<std::int64_t> n(f.size() + 8, 0);
            for (std::size_t i = 1; i < f.size(); i++) n[i - 1] = detail::atoi(f[i]);
            const auto &op = f[0];
            auto len = f.size();
            if (op == "athlete" && len >= 6) {
                athletes_[n[0]] = {f[2], f[3], f[4], n[4] != 0};
            } else if (op == "exercise" && len >= 4) {
                exercises_[n[0]] = {n[0], f[2], f[3]};
            } else if (op == "workout" && len >= 6) {
                workouts_[n[0]] = {n[1], n[2], f[4], detail::no_dash(f[5])};
            } else if (op == "set" && len >= 6) {
                sets_[n[0]] = {n[0], n[1], n[2], n[3], n[4]};
            } else if (op == "tag" && len >= 3) {
                tags_.insert({n[0], f[2]});
            } else if (op == "record" && len >= 8) {
                records_[n[0]] = {n[0], n[1], n[2], n[3], n[4], n[5], n[6]};
            } else if (op == "club" && len >= 5) {
                clubs_[n[0]] = {f[2], n[2], n[3] != 0};
            } else if (op == "member" && len >= 5) {
                members_[{n[0], n[1]}] = {n[1], f[3], n[3]};
            } else if (op == "invite" && len >= 3) {
                invites_.insert({n[0], n[1]});
            } else if (op == "follow" && len >= 3) {
                follows_.insert({n[0], n[1]});
            } else if (op == "comment" && len >= 7) {
                std::string text_of = f[6];
                for (std::size_t i = 7; i < len; i++) text_of += " " + f[i];
                comments_[n[0]] = {n[0], n[1], f[3], n[3], n[4], text_of};
            } else if (op == "upload" && len >= 8) {
                uploads_[n[0]] = {n[1], n[2], f[4], detail::no_dash(f[5]), f[6], n[6], {}};
            } else if (op == "line" && len >= 5) {
                auto it = uploads_.find(n[0]);
                if (it != uploads_.end()) it->second.lines.emplace_back(n[1], n[2], n[3]);
            } else if (op == "today" && len >= 2) {
                today_ = n[0];
            } else if (op == "limit" && len >= 3 && n[0] > 0 && n[1] > 0) {
                most_ = n[0];
                per_ = n[1];
            } else if (op == "ttl" && len >= 2) {
                ttl_ = n[0];
            } else if (op == "fault" && len >= 4) {
                faults_[f[1] + " " + std::to_string(n[1])] = f[3];
            } else if (op == "ids" && len >= 2) {
                ids = n[0];
            }
        }
        std::int64_t top = 0;
        auto last = [&top](const auto &m) {
            if (!m.empty()) top = std::max(top, m.rbegin()->first);
        };
        last(athletes_);
        last(exercises_);
        last(workouts_);
        last(sets_);
        last(records_);
        last(clubs_);
        last(comments_);
        last(uploads_);
        next_id_ = std::max(ids, top + 1);
    }

  public:
    Client(const std::string &text, std::string save) : save_(std::move(save)) { parse(text); }

    // Sessions and the site.

    // Creates an athlete and returns its id.
    std::int64_t @@ll_register(«const std::string &handle, const std::string &password, const std::string &name») {
        return open_call([&] {
            detail::check_slug(handle);
            detail::check_word(password);
            detail::check_word(name);
            if (find_athlete(handle)) throw Conflict("handle " + handle + " taken");
            std::int64_t id = new_id();
            athletes_[id] = {handle, password, name, false};
            return id;
        });
    }

    // Starts a session and returns its token.
    std::string @@ll_login(«const std::string &handle, const std::string &password») {
        return open_call([&] {
            detail::check_slug(handle);
            detail::check_word(password);
            std::int64_t id = find_athlete(handle);
            if (!id || athletes_.at(id).password != password) throw Denied("bad credentials");
            std::string token = "tok" + std::to_string(++logins_);
            sessions_[token] = {id, 0};
            return token;
        });
    }

    // Ends the session.
    void @@ll_logout(«const std::string &token») {
        run(token, false, [&](std::int64_t) { sessions_.erase(token); });
    }

    // Your athlete id.
    std::int64_t @@ll_whoami(«const std::string &token») {
        return run(token, true, [](std::int64_t me) { return me; });
    }

    // The site's current day.
    std::int64_t @@ll_today(«const std::string &token») {
        return run(token, true, [&](std::int64_t) { return today_; });
    }

    // How many more metered calls the window allows, or -1 without a rate limit.
    std::int64_t @@ll_quota(«const std::string &token») {
        return run(token, false, [&](std::int64_t) -> std::int64_t {
            if (most_ == 0) return -1;
            if (window_of() != window_) return most_;
            return most_ - used_;
        });
    }

    // How many ticks to wait before a metered call can succeed.
    std::int64_t @@ll_retry_after(«const std::string &token») {
        return run(token, false, [&](std::int64_t) -> std::int64_t {
            if (most_ == 0) return 0;
            std::int64_t w = window_of();
            if (w != window_ || used_ < most_) return 0;
            return (w + 1) * per_ - clock_;
        });
    }

    // Lets ticks pass.
    void @@ll_wait(«const std::string &token, std::int64_t ticks») {
        run(token, false, [&](std::int64_t) {
            detail::check_range(ticks, 1, detail::kMaxWait, "ticks");
            clock_ += ticks - 1;
        });
    }

    // Athletes.

    Athlete @@ll_athlete_get(«const std::string &token, std::int64_t athlete_id») {
        return run(token, true, [&](std::int64_t) { return athlete_view(athlete_id, athlete(athlete_id)); });
    }

    Athlete @@ll_athlete_find(«const std::string &token, const std::string &handle») {
        return run(token, true, [&](std::int64_t) {
            detail::check_slug(handle);
            std::int64_t id = find_athlete(handle);
            if (!id) throw NotFound("no athlete " + handle);
            return athlete_view(id, athletes_.at(id));
        });
    }

    std::vector<Athlete> @@ll_athletes_get_many(«const std::string &token, const std::vector<std::int64_t> &ids») {
        return run(token, true, [&](std::int64_t) {
            std::vector<Athlete> out;
            for (auto id : detail::id_list(ids, detail::kBatchMax)) out.push_back(athlete_view(id, athlete(id)));
            return out;
        });
    }

    // A page of athletes by id.
    Page<Athlete> @@ll_athletes_list(«const std::string &token, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t) {
            auto off = detail::cursor_offset(cursor, limit);
            std::vector<Athlete> out;
            for (const auto &[id, a] : athletes_) out.push_back(athlete_view(id, a));
            return detail::slice(out, off, limit);
        });
    }

    // A page of athletes whose handle starts with the prefix, by handle.
    Page<Athlete> @@ll_athletes_search(«const std::string &token, const std::string &prefix, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t) {
            auto off = detail::cursor_offset(cursor, limit);
            if (!prefix.empty()) detail::check_slug(prefix);
            std::vector<Athlete> out;
            for (const auto &[id, a] : athletes_)
                if (a.handle.compare(0, prefix.size(), prefix) == 0) out.push_back(athlete_view(id, a));
            std::sort(out.begin(), out.end(), [](const Athlete &x, const Athlete &y) { return x.handle < y.handle; });
            return detail::slice(out, off, limit);
        });
    }

    // Sets your display name.
    void @@ll_athlete_rename(«const std::string &token, const std::string &name») {
        run(token, true, [&](std::int64_t me) {
            detail::check_word(name);
            athletes_.at(me).name = name;
        });
    }

    // Hides or shows your training.
    void @@ll_athlete_set_hidden(«const std::string &token, bool hidden») {
        run(token, true, [&](std::int64_t me) { athletes_.at(me).hidden = hidden; });
    }

    // An athlete's training totals.
    Stats @@ll_athlete_stats(«const std::string &token, std::int64_t athlete_id») {
        return run(token, true, [&](std::int64_t me) {
            athlete(athlete_id);
            see(me, athlete_id);
            Stats st;
            std::set<std::int64_t> mine;
            for (const auto &[id, w] : workouts_)
                if (w.athlete == athlete_id) mine.insert(id);
            st.workouts = static_cast<std::int64_t>(mine.size());
            for (const auto &[id, s] : sets_) {
                if (mine.count(s.workout)) {
                    st.sets++;
                    st.volume += s.grams * s.reps;
                }
            }
            for (const auto &[id, r] : records_)
                if (r.athlete == athlete_id) st.records++;
            return st;
        });
    }

    // Exercises.

    Exercise @@ll_exercise_get(«const std::string &token, std::int64_t exercise_id») {
        return run(token, true, [&](std::int64_t) { return exercise(exercise_id); });
    }

    Exercise @@ll_exercise_find(«const std::string &token, const std::string &name») {
        return run(token, true, [&](std::int64_t) {
            detail::check_slug(name);
            for (const auto &[id, e] : exercises_)
                if (e.name == name) return e;
            throw NotFound("no exercise " + name);
        });
    }

    std::vector<Exercise> @@ll_exercises_get_many(«const std::string &token, const std::vector<std::int64_t> &ids») {
        return run(token, true, [&](std::int64_t) {
            std::vector<Exercise> out;
            for (auto id : detail::id_list(ids, detail::kBatchMax)) out.push_back(exercise(id));
            return out;
        });
    }

    // A page of exercises by id.
    Page<Exercise> @@ll_exercises_list(«const std::string &token, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t) {
            auto off = detail::cursor_offset(cursor, limit);
            std::vector<Exercise> out;
            for (const auto &[id, e] : exercises_) out.push_back(e);
            return detail::slice(out, off, limit);
        });
    }

    // A page of a group's exercises by name.
    Page<Exercise> @@ll_exercises_in_group(«const std::string &token, const std::string &group, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t) {
            auto off = detail::cursor_offset(cursor, limit);
            detail::check_slug(group);
            std::vector<Exercise> out;
            for (const auto &[id, e] : exercises_)
                if (e.group == group) out.push_back(e);
            std::sort(out.begin(), out.end(), [](const Exercise &x, const Exercise &y) { return x.name < y.name; });
            return detail::slice(out, off, limit);
        });
    }

    // Adds an exercise to the catalog and returns its id.
    std::int64_t @@ll_exercise_create(«const std::string &token, const std::string &name, const std::string &group») {
        return run(token, true, [&](std::int64_t) {
            detail::check_slug(name);
            detail::check_slug(group);
            for (const auto &[id, e] : exercises_)
                if (e.name == name) throw Conflict("exercise " + name + " exists");
            std::int64_t id = new_id();
            exercises_[id] = {id, name, group};
            return id;
        });
    }

    // Workouts.

    // Creates an empty workout of yours and returns its id.
    std::int64_t @@ll_workout_create(«const std::string &token, std::int64_t day, const std::string &title») {
        return run(token, true, [&](std::int64_t me) {
            detail::check_day(day);
            detail::check_word(title);
            return make_workout(me, day, title, "");
        });
    }

    Workout @@ll_workout_get(«const std::string &token, std::int64_t workout_id») {
        return run(token, true, [&](std::int64_t me) {
            see(me, workout(workout_id).athlete);
            return workout_views({workout_id}).front();
        });
    }

    // The athlete's workout with a key.
    Workout @@ll_workout_find(«const std::string &token, std::int64_t athlete_id, const std::string &key») {
        return run(token, true, [&](std::int64_t me) {
            detail::check_word(key);
            athlete(athlete_id);
            see(me, athlete_id);
            for (const auto &[id, w] : workouts_)
                if (w.athlete == athlete_id && w.key == key) return workout_views({id}).front();
            throw NotFound("no workout with key " + key);
        });
    }

    std::vector<Workout> @@ll_workouts_get_many(«const std::string &token, const std::vector<std::int64_t> &ids») {
        return run(token, true, [&](std::int64_t me) {
            auto want = detail::id_list(ids, detail::kBatchMax);
            std::vector<std::int64_t> owners;
            for (auto id : want) owners.push_back(workout(id).athlete);
            for (auto a : owners) see(me, a);
            return workout_views(want);
        });
    }

    // A page of the athlete's workouts on days first to last, by day then id.
    Page<Workout> @@ll_workouts_list(«const std::string &token, std::int64_t athlete_id, std::int64_t first, std::int64_t last, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t me) {
            auto off = detail::cursor_offset(cursor, limit);
            detail::check_day(first);
            detail::check_day(last);
            if (first > last) throw Invalid("first day after last");
            athlete(athlete_id);
            see(me, athlete_id);
            std::vector<std::pair<std::int64_t, std::int64_t>> keys;
            for (const auto &[id, w] : workouts_)
                if (w.athlete == athlete_id && w.day >= first && w.day <= last) keys.emplace_back(w.day, id);
            std::sort(keys.begin(), keys.end());
            std::vector<std::int64_t> ids;
            for (const auto &k : keys) ids.push_back(k.second);
            return detail::slice(workout_views(ids), off, limit);
        });
    }

    // A page of the workouts of athletes you follow, latest day first, then highest id.
    Page<Workout> @@ll_feed(«const std::string &token, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t me) {
            auto off = detail::cursor_offset(cursor, limit);
            std::vector<std::pair<std::int64_t, std::int64_t>> keys;
            for (const auto &[id, w] : workouts_)
                if (follows_.count({me, w.athlete}) && can_see(me, w.athlete)) keys.emplace_back(w.day, id);
            std::sort(keys.rbegin(), keys.rend());
            std::vector<std::int64_t> ids;
            for (const auto &k : keys) ids.push_back(k.second);
            return detail::slice(workout_views(ids), off, limit);
        });
    }

    void @@ll_workout_rename(«const std::string &token, std::int64_t workout_id, const std::string &title») {
        run(token, true, [&](std::int64_t me) {
            detail::check_word(title);
            own_workout(me, workout_id).title = title;
        });
    }

    void @@ll_workout_move(«const std::string &token, std::int64_t workout_id, std::int64_t day») {
        run(token, true, [&](std::int64_t me) {
            detail::check_day(day);
            own_workout(me, workout_id).day = day;
        });
    }

    // Deletes a workout with its sets, tags and comments.
    void @@ll_workout_delete(«const std::string &token, std::int64_t workout_id») {
        run(token, true, [&](std::int64_t me) {
            own_workout(me, workout_id);
            workouts_.erase(workout_id);
            std::erase_if(sets_, [&](const auto &kv) { return kv.second.workout == workout_id; });
            std::erase_if(tags_, [&](const auto &t) { return t.first == workout_id; });
            std::erase_if(comments_, [&](const auto &kv) { return kv.second.kind == "workout" && kv.second.target == workout_id; });
        });
    }

    // Copies a workout you can see into a new one of yours and returns its id.
    std::int64_t @@ll_workout_copy(«const std::string &token, std::int64_t workout_id, std::int64_t day») {
        return run(token, true, [&](std::int64_t me) {
            detail::check_day(day);
            auto src = workout(workout_id);
            see(me, src.athlete);
            std::int64_t w = make_workout(me, day, src.title, "");
            for (const auto &s : sets_of(workout_id)) add_set(w, s.exercise, s.grams, s.reps);
            return w;
        });
    }

    void @@ll_workout_tag(«const std::string &token, std::int64_t workout_id, const std::string &tag») {
        run(token, true, [&](std::int64_t me) {
            detail::check_slug(tag);
            own_workout(me, workout_id);
            if (tags_.count({workout_id, tag})) throw Conflict("already tagged " + tag);
            auto n = std::count_if(tags_.begin(), tags_.end(), [&](const auto &t) { return t.first == workout_id; });
            if (static_cast<std::size_t>(n) >= detail::kTagsMax) throw Conflict("too many tags");
            tags_.insert({workout_id, tag});
        });
    }

    void @@ll_workout_untag(«const std::string &token, std::int64_t workout_id, const std::string &tag») {
        run(token, true, [&](std::int64_t me) {
            detail::check_slug(tag);
            own_workout(me, workout_id);
            if (!tags_.erase({workout_id, tag})) throw NotFound("not tagged " + tag);
        });
    }

    // A workout's tags in ascending order.
    std::vector<std::string> @@ll_workout_tags(«const std::string &token, std::int64_t workout_id») {
        return run(token, true, [&](std::int64_t me) {
            see(me, workout(workout_id).athlete);
            std::vector<std::string> out;
            for (const auto &[w, t] : tags_)
                if (w == workout_id) out.push_back(t);
            return out;
        });
    }

    // A page of the athlete's workouts with a tag, by id.
    Page<Workout> @@ll_workouts_tagged(«const std::string &token, std::int64_t athlete_id, const std::string &tag, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t me) {
            auto off = detail::cursor_offset(cursor, limit);
            detail::check_slug(tag);
            athlete(athlete_id);
            see(me, athlete_id);
            std::vector<std::int64_t> ids;
            for (const auto &[id, w] : workouts_)
                if (w.athlete == athlete_id && tags_.count({id, tag})) ids.push_back(id);
            return detail::slice(workout_views(ids), off, limit);
        });
    }

    // Sets.

    // Adds a set to a workout of yours and returns its id.
    std::int64_t @@ll_set_add(«const std::string &token, std::int64_t workout_id, std::int64_t exercise_id, std::int64_t grams, std::int64_t reps») {
        return run(token, true, [&](std::int64_t me) {
            detail::check_load(grams, reps);
            auto owner = workout(workout_id).athlete;
            exercise(exercise_id);
            own(me, owner);
            if (sets_of(workout_id).size() >= detail::kSetsMax) throw Conflict("workout is full");
            return add_set(workout_id, exercise_id, grams, reps);
        });
    }

    Set @@ll_set_get(«const std::string &token, std::int64_t set_id») {
        return run(token, true, [&](std::int64_t me) {
            const auto &s = detail::lookup(sets_, set_id, "set");
            see(me, workouts_.at(s.workout).athlete);
            return s;
        });
    }

    // Changes a set's weight and reps.
    void @@ll_set_update(«const std::string &token, std::int64_t set_id, std::int64_t grams, std::int64_t reps») {
        run(token, true, [&](std::int64_t me) {
            detail::check_load(grams, reps);
            auto &s = detail::lookup(sets_, set_id, "set");
            auto w = workouts_.at(s.workout);
            own(me, w.athlete);
            s.grams = grams;
            s.reps = reps;
            bump(w.athlete, s.exercise, grams, reps, w.day, s.workout);
        });
    }

    void @@ll_set_delete(«const std::string &token, std::int64_t set_id») {
        run(token, true, [&](std::int64_t me) {
            own(me, workouts_.at(detail::lookup(sets_, set_id, "set").workout).athlete);
            sets_.erase(set_id);
        });
    }

    // A page of a workout's sets by id.
    Page<Set> @@ll_sets_list(«const std::string &token, std::int64_t workout_id, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t me) {
            auto off = detail::cursor_offset(cursor, limit);
            see(me, workout(workout_id).athlete);
            return detail::slice(sets_of(workout_id), off, limit);
        });
    }

    // Every set of up to 20 workouts, by workout id then set id.
    std::vector<Set> @@ll_sets_for_workouts(«const std::string &token, const std::vector<std::int64_t> &ids») {
        return run(token, true, [&](std::int64_t me) {
            auto want = detail::id_list(ids, detail::kSetBatchMax);
            std::vector<std::int64_t> owners;
            for (auto id : want) owners.push_back(workout(id).athlete);
            for (auto a : owners) see(me, a);
            std::vector<Set> out;
            for (auto id : want)
                for (const auto &s : sets_of(id)) out.push_back(s);
            return out;
        });
    }

    // A page of the athlete's sets of an exercise, by id.
    Page<Set> @@ll_sets_by_exercise(«const std::string &token, std::int64_t athlete_id, std::int64_t exercise_id, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t me) {
            auto off = detail::cursor_offset(cursor, limit);
            athlete(athlete_id);
            exercise(exercise_id);
            see(me, athlete_id);
            std::vector<Set> out;
            for (const auto &[id, s] : sets_)
                if (s.exercise == exercise_id && workouts_.at(s.workout).athlete == athlete_id) out.push_back(s);
            return detail::slice(out, off, limit);
        });
    }

    // Personal records.

    Record @@ll_record_get(«const std::string &token, std::int64_t record_id») {
        return run(token, true, [&](std::int64_t me) {
            const auto &r = detail::lookup(records_, record_id, "record");
            see(me, r.athlete);
            return r;
        });
    }

    // The athlete's record for an exercise.
    Record @@ll_record_find(«const std::string &token, std::int64_t athlete_id, std::int64_t exercise_id») {
        return run(token, true, [&](std::int64_t me) {
            athlete(athlete_id);
            exercise(exercise_id);
            see(me, athlete_id);
            for (const auto &[id, r] : records_)
                if (r.athlete == athlete_id && r.exercise == exercise_id) return r;
            throw NotFound("no record");
        });
    }

    std::vector<Record> @@ll_records_get_many(«const std::string &token, const std::vector<std::int64_t> &ids») {
        return run(token, true, [&](std::int64_t me) {
            std::vector<Record> out;
            for (auto id : detail::id_list(ids, detail::kBatchMax)) out.push_back(detail::lookup(records_, id, "record"));
            for (const auto &r : out) see(me, r.athlete);
            return out;
        });
    }

    // A page of the athlete's records by exercise id.
    Page<Record> @@ll_records_list(«const std::string &token, std::int64_t athlete_id, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t me) {
            auto off = detail::cursor_offset(cursor, limit);
            athlete(athlete_id);
            see(me, athlete_id);
            return record_page(athlete_id, 0, off, limit);
        });
    }

    // A page of the athlete's records from a day on, by exercise id.
    Page<Record> @@ll_records_since(«const std::string &token, std::int64_t athlete_id, std::int64_t day, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t me) {
            auto off = detail::cursor_offset(cursor, limit);
            detail::check_day(day);
            athlete(athlete_id);
            see(me, athlete_id);
            return record_page(athlete_id, day, off, limit);
        });
    }

    // Clubs.

    // Founds a club you own and returns its id.
    std::int64_t @@ll_club_create(«const std::string &token, const std::string &name, bool open») {
        return run(token, true, [&](std::int64_t me) {
            detail::check_slug(name);
            if (club_id_by_name(name)) throw Conflict("club " + name + " exists");
            std::int64_t id = new_id();
            clubs_[id] = {name, me, open};
            members_[{id, me}] = {me, "owner", today_};
            return id;
        });
    }

    Club @@ll_club_get(«const std::string &token, std::int64_t club_id») {
        return run(token, true, [&](std::int64_t) {
            club(club_id);
            return club_view(club_id);
        });
    }

    Club @@ll_club_find(«const std::string &token, const std::string &name») {
        return run(token, true, [&](std::int64_t) {
            detail::check_slug(name);
            std::int64_t id = club_id_by_name(name);
            if (!id) throw NotFound("no club " + name);
            return club_view(id);
        });
    }

    // A page of clubs by id.
    Page<Club> @@ll_clubs_list(«const std::string &token, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t) {
            auto off = detail::cursor_offset(cursor, limit);
            std::vector<Club> out;
            for (const auto &[id, k] : clubs_) out.push_back(club_view(id));
            return detail::slice(out, off, limit);
        });
    }

    // A page of the clubs an athlete belongs to, by id.
    Page<Club> @@ll_clubs_of(«const std::string &token, std::int64_t athlete_id, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t) {
            auto off = detail::cursor_offset(cursor, limit);
            athlete(athlete_id);
            std::vector<Club> out;
            for (const auto &[key, m] : members_)
                if (key.second == athlete_id) out.push_back(club_view(key.first));
            return detail::slice(out, off, limit);
        });
    }

    // Joins an open club or one that invited you.
    void @@ll_club_join(«const std::string &token, std::int64_t club_id») {
        run(token, true, [&](std::int64_t me) {
            bool open = club(club_id).open;
            bool member = members_.count({club_id, me}) > 0;
            bool invited = invites_.count({club_id, me}) > 0;
            if (!open && !member && !invited) throw Denied("club is closed");
            if (member) throw Conflict("already a member");
            invites_.erase({club_id, me});
            members_[{club_id, me}] = {me, "member", today_};
        });
    }

    void @@ll_club_leave(«const std::string &token, std::int64_t club_id») {
        run(token, true, [&](std::int64_t me) {
            club(club_id);
            auto r = role(club_id, me);
            if (r.empty()) throw NotFound("not a member");
            if (r == "owner") throw Conflict("the owner cannot leave");
            members_.erase({club_id, me});
        });
    }

    // A page of a club's members by athlete id.
    Page<Member> @@ll_club_members(«const std::string &token, std::int64_t club_id, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t) {
            auto off = detail::cursor_offset(cursor, limit);
            club(club_id);
            std::vector<Member> out;
            for (const auto &[key, m] : members_)
                if (key.first == club_id) out.push_back(m);
            return detail::slice(out, off, limit);
        });
    }

    std::string @@ll_club_role(«const std::string &token, std::int64_t club_id, std::int64_t athlete_id») {
        return run(token, true, [&](std::int64_t) {
            club(club_id);
            athlete(athlete_id);
            auto r = role(club_id, athlete_id);
            if (r.empty()) throw NotFound("not a member");
            return r;
        });
    }

    // Makes a member an admin or a plain member.
    void @@ll_club_set_role(«const std::string &token, std::int64_t club_id, std::int64_t athlete_id, const std::string &new_role») {
        run(token, true, [&](std::int64_t me) {
            if (new_role != "admin" && new_role != "member") throw Invalid("bad role " + new_role);
            std::int64_t owner = club(club_id).owner;
            athlete(athlete_id);
            if (role(club_id, athlete_id).empty()) throw NotFound("not a member");
            if (owner != me) throw Denied("not the owner");
            if (athlete_id == owner) throw Conflict("the owner keeps its role");
            members_.at({club_id, athlete_id}).role = new_role;
        });
    }

    // Removes a member.
    void @@ll_club_kick(«const std::string &token, std::int64_t club_id, std::int64_t athlete_id») {
        run(token, true, [&](std::int64_t me) {
            club(club_id);
            athlete(athlete_id);
            auto target = role(club_id, athlete_id);
            if (target.empty()) throw NotFound("not a member");
            auto mine = role(club_id, me);
            if (!(mine == "owner" || (mine == "admin" && target == "member"))) throw Denied("not allowed");
            if (target == "owner") throw Conflict("the owner cannot be removed");
            members_.erase({club_id, athlete_id});
        });
    }

    // Invites an athlete to a club.
    void @@ll_club_invite(«const std::string &token, std::int64_t club_id, std::int64_t athlete_id») {
        run(token, true, [&](std::int64_t me) {
            club(club_id);
            athlete(athlete_id);
            if (!is_admin(club_id, me)) throw Denied("not an admin");
            if (!role(club_id, athlete_id).empty() || invites_.count({club_id, athlete_id})) throw Conflict("already a member or invited");
            invites_.insert({club_id, athlete_id});
        });
    }

    // A page of the ids of invited athletes, ascending.
    Page<std::int64_t> @@ll_club_invites(«const std::string &token, std::int64_t club_id, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t me) {
            auto off = detail::cursor_offset(cursor, limit);
            club(club_id);
            if (!is_admin(club_id, me)) throw Denied("not an admin");
            std::vector<std::int64_t> ids;
            for (const auto &[k, a] : invites_)
                if (k == club_id) ids.push_back(a);
            return detail::slice(ids, off, limit);
        });
    }

    // Renames a club you own.
    void @@ll_club_rename(«const std::string &token, std::int64_t club_id, const std::string &name») {
        run(token, true, [&](std::int64_t me) {
            detail::check_slug(name);
            auto &k = club(club_id);
            if (k.owner != me) throw Denied("not the owner");
            if (club_id_by_name(name)) throw Conflict("club " + name + " exists");
            k.name = name;
        });
    }

    // Makes a member the owner of a club you own.
    void @@ll_club_transfer(«const std::string &token, std::int64_t club_id, std::int64_t athlete_id») {
        run(token, true, [&](std::int64_t me) {
            auto &k = club(club_id);
            athlete(athlete_id);
            if (role(club_id, athlete_id).empty()) throw NotFound("not a member");
            if (k.owner != me) throw Denied("not the owner");
            if (athlete_id == me) throw Conflict("already the owner");
            members_.at({club_id, me}).role = "admin";
            members_.at({club_id, athlete_id}).role = "owner";
            k.owner = athlete_id;
        });
    }

    // Comments.

    // Comments on a workout, a record or a club and returns the comment's id.
    std::int64_t @@ll_comment_post(«const std::string &token, const std::string &kind, std::int64_t target, const std::string &text») {
        return run(token, true, [&](std::int64_t me) {
            detail::check_kind(kind);
            detail::check_text(text);
            std::int64_t owner = target_owner(kind, target);
            if (kind == "club") {
                if (role(target, me).empty()) throw Denied("not a member");
            } else {
                see(me, owner);
            }
            auto f = fault("post");
            if (f == "retryable" || f == "failed") throw Retryable("try again");
            std::int64_t id = new_id();
            comments_[id] = {id, me, kind, target, today_, text};
            if (f == "lost") throw Retryable("try again");
            return id;
        });
    }

    Comment @@ll_comment_get(«const std::string &token, std::int64_t comment_id») {
        return run(token, true, [&](std::int64_t me) {
            auto k = detail::lookup(comments_, comment_id, "comment");
            see_target(me, k.kind, k.target);
            return k;
        });
    }

    // Replaces the text of your comment.
    void @@ll_comment_edit(«const std::string &token, std::int64_t comment_id, const std::string &text») {
        run(token, true, [&](std::int64_t me) {
            detail::check_text(text);
            auto &k = detail::lookup(comments_, comment_id, "comment");
            own(me, k.author);
            k.text = text;
        });
    }

    void @@ll_comment_delete(«const std::string &token, std::int64_t comment_id») {
        run(token, true, [&](std::int64_t me) {
            auto k = detail::lookup(comments_, comment_id, "comment");
            std::int64_t owner = target_owner(k.kind, k.target);
            bool allowed = k.kind == "club" ? is_admin(k.target, me) : owner == me;
            if (k.author != me && !allowed) throw Denied("not allowed");
            comments_.erase(comment_id);
        });
    }

    // A page of the comments on a target, by id.
    Page<Comment> @@ll_comments_list(«const std::string &token, const std::string &kind, std::int64_t target, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t me) {
            auto off = detail::cursor_offset(cursor, limit);
            detail::check_kind(kind);
            see_target(me, kind, target);
            std::vector<Comment> out;
            for (const auto &[id, k] : comments_)
                if (k.kind == kind && k.target == target) out.push_back(k);
            return detail::slice(out, off, limit);
        });
    }

    // A page of an athlete's comments you can see, by id.
    Page<Comment> @@ll_comments_by(«const std::string &token, std::int64_t athlete_id, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t me) {
            auto off = detail::cursor_offset(cursor, limit);
            athlete(athlete_id);
            std::vector<Comment> out;
            for (const auto &[id, k] : comments_) {
                std::int64_t owner = target_owner(k.kind, k.target);
                if (k.author == athlete_id && (owner == 0 || can_see(me, owner))) out.push_back(k);
            }
            return detail::slice(out, off, limit);
        });
    }

    std::int64_t @@ll_comments_count(«const std::string &token, const std::string &kind, std::int64_t target») {
        return run(token, true, [&](std::int64_t me) {
            detail::check_kind(kind);
            see_target(me, kind, target);
            std::int64_t n = 0;
            for (const auto &[id, k] : comments_)
                if (k.kind == kind && k.target == target) n++;
            return n;
        });
    }

    // Follows.

    void @@ll_follow(«const std::string &token, std::int64_t athlete_id») {
        run(token, true, [&](std::int64_t me) {
            athlete(athlete_id);
            if (athlete_id == me || !follows_.insert({me, athlete_id}).second) throw Conflict("cannot follow");
        });
    }

    void @@ll_unfollow(«const std::string &token, std::int64_t athlete_id») {
        run(token, true, [&](std::int64_t me) {
            athlete(athlete_id);
            if (!follows_.erase({me, athlete_id})) throw NotFound("not following");
        });
    }

    // A page of the ids of the athlete's followers, ascending.
    Page<std::int64_t> @@ll_followers(«const std::string &token, std::int64_t athlete_id, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t) { return follow_ids(athlete_id, true, cursor, limit); });
    }

    // A page of the ids of the athletes the athlete follows, ascending.
    Page<std::int64_t> @@ll_following(«const std::string &token, std::int64_t athlete_id, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t) { return follow_ids(athlete_id, false, cursor, limit); });
    }

    // Whether follower follows followee.
    bool @@ll_follows(«const std::string &token, std::int64_t follower, std::int64_t followee») {
        return run(token, true, [&](std::int64_t) {
            athlete(follower);
            athlete(followee);
            return follows_.count({follower, followee}) > 0;
        });
    }

    // Uploads.

    // Opens an upload of a workout of yours and returns its id.
    std::int64_t @@ll_upload_begin(«const std::string &token, std::int64_t day, const std::string &title, const std::string &key») {
        return run(token, true, [&](std::int64_t me) {
            detail::check_day(day);
            detail::check_word(title);
            if (!key.empty()) {
                detail::check_word(key);
                for (const auto &[id, w] : workouts_)
                    if (w.athlete == me && w.key == key) throw Conflict("key " + key + " in use");
                for (const auto &[id, u] : uploads_)
                    if (u.athlete == me && u.key == key && u.state != "committed") throw Conflict("key " + key + " in use");
            }
            auto f = fault("begin");
            if (f == "retryable" || f == "failed") throw Retryable("try again");
            std::int64_t id = new_id();
            uploads_[id] = {me, day, title, key, "open", 0, {}};
            if (f == "lost") throw Retryable("try again");
            return id;
        });
    }

    // Adds a line to an open upload and returns how many it has.
    std::int64_t @@ll_upload_add(«const std::string &token, std::int64_t upload_id, std::int64_t exercise_id, std::int64_t grams, std::int64_t reps») {
        return run(token, true, [&](std::int64_t me) {
            detail::check_load(grams, reps);
            auto &u = detail::lookup(uploads_, upload_id, "upload");
            exercise(exercise_id);
            own(me, u.athlete);
            if (u.state != "open") throw Conflict("upload is " + u.state);
            if (u.lines.size() >= detail::kSetsMax) throw Conflict("upload is full");
            auto f = fault("add");
            if (f == "retryable") throw Retryable("try again");
            if (f == "failed") {
                u.state = "failed";
                throw Failed("upload damaged");
            }
            u.lines.emplace_back(exercise_id, grams, reps);
            if (f == "lost") throw Retryable("try again");
            return static_cast<std::int64_t>(u.lines.size());
        });
    }

    // Creates the upload's workout and returns its id.
    std::int64_t @@ll_upload_commit(«const std::string &token, std::int64_t upload_id») {
        return run(token, true, [&](std::int64_t me) {
            auto &u = upload(me, upload_id);
            if (u.state != "open") throw Conflict("upload is " + u.state);
            if (u.lines.empty()) throw Conflict("upload is empty");
            auto f = fault("commit");
            if (f == "retryable") throw Retryable("try again");
            if (f == "failed") {
                u.state = "failed";
                throw Failed("upload damaged");
            }
            std::int64_t w = make_workout(me, u.day, u.title, u.key);
            for (const auto &[e, g, r] : u.lines) add_set(w, e, g, r);
            u.state = "committed";
            u.workout = w;
            u.lines.clear();
            if (f == "lost") throw Retryable("try again");
            return w;
        });
    }

    // Deletes an open or failed upload.
    void @@ll_upload_abort(«const std::string &token, std::int64_t upload_id») {
        run(token, true, [&](std::int64_t me) {
            if (upload(me, upload_id).state == "committed") throw Conflict("upload is committed");
            uploads_.erase(upload_id);
        });
    }

    Upload @@ll_upload_get(«const std::string &token, std::int64_t upload_id») {
        return run(token, true, [&](std::int64_t me) { return upload_view(upload_id, upload(me, upload_id)); });
    }

    // A page of your uploads by id.
    Page<Upload> @@ll_uploads_list(«const std::string &token, const std::string &cursor, std::int64_t limit») {
        return run(token, true, [&](std::int64_t me) {
            auto off = detail::cursor_offset(cursor, limit);
            std::vector<Upload> out;
            for (const auto &[id, u] : uploads_)
                if (u.athlete == me) out.push_back(upload_view(id, u));
            return detail::slice(out, off, limit);
        });
    }
};

// Loads the site. Not counted as a call.
inline Client connect() {
    std::ifstream in("liftlog_fixture.txt");
    std::stringstream ss;
    ss << in.rdbuf();
    return Client(ss.str(), "liftlog_state.txt");
}

}  // namespace liftlog
