#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "kvtape.hpp"
#include "liftlog.hpp"

namespace {

const std::string kTape = "lift";
constexpr std::int64_t kScan = 100;
constexpr std::int64_t kPage = 50;
constexpr std::size_t kSetBatch = 20;
constexpr std::size_t kExBatch = 50;
constexpr std::int64_t kLastDay = 100000;

const std::set<std::string> kKeywords = {"select", "from", "where", "group", "by",  "order", "asc",
                                         "desc",   "limit", "and",  "or",    "not", "count", "sum",
                                         "min",    "max",  "avg",   "workouts", "lifts"};
const std::set<std::string> kCompare = {"=", "!=", "<", "<=", ">", ">="};

std::string kind_of(const liftlog::Error &e) {
    if (dynamic_cast<const liftlog::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const liftlog::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const liftlog::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const liftlog::Denied *>(&e)) return "denied";
    if (dynamic_cast<const liftlog::Unauthorized *>(&e)) return "unauthorized";
    if (dynamic_cast<const liftlog::Expired *>(&e)) return "expired";
    if (dynamic_cast<const liftlog::RateLimited *>(&e)) return "rate_limited";
    if (dynamic_cast<const liftlog::Retryable *>(&e)) return "retryable";
    return "failed";
}

// Calls liftlog with a token, riding out the rate limit and expiry.
class Session {
  public:
    Session(liftlog::Client &client, std::string handle, std::string password, std::string token)
        : client_(client), handle_(std::move(handle)), password_(std::move(password)), token_(std::move(token)) {}

    template <class F>
    auto call(F f) {
        for (;;) {
            try {
                return f(client_, token_);
            } catch (const liftlog::RateLimited &) {
                pause();
            } catch (const liftlog::Expired &) {
                relogin();
            }
        }
    }

  private:
    void relogin() { token_ = client_.@@ll_login(«handle_, password_»); }

    // Waits out the rate limit's window. Neither call here is metered.
    void pause() {
        std::int64_t ticks = 0;
        for (;;) {
            try {
                ticks = client_.@@ll_retry_after(«token_»);
                break;
            } catch (const liftlog::Expired &) {
                relogin();
            }
        }
        while (ticks > 0) {
            try {
                client_.@@ll_wait(«token_, ticks»);
                return;
            } catch (const liftlog::Expired &) {
                relogin();
            }
        }
    }

    liftlog::Client &client_;
    std::string handle_, password_, token_;
};

bool starts_with(const std::string &s, const std::string &prefix) { return s.rfind(prefix, 0) == 0; }

// An integer, or a name when is_name.
struct Value {
    std::int64_t n = 0;
    std::string s;
    bool is_name = false;
};

int compare(const Value &a, const Value &b) {
    if (a.is_name) {
        const int c = a.s.compare(b.s);
        return (c > 0) - (c < 0);
    }
    if (a.n < b.n) return -1;
    return a.n > b.n ? 1 : 0;
}

std::string text_of(const Value &v) { return v.is_name ? v.s : std::to_string(v.n); }

Value int_value(std::int64_t n) { return Value{n, "", false}; }

Value name_value(std::string s) { return Value{0, std::move(s), true}; }

using Row = std::map<std::string, Value>;

struct Tables {
    std::vector<Row> workouts, lifts;
};

using Keys = std::map<std::string, std::int64_t>;

template <class T>
std::vector<std::vector<T>> chunks(const std::vector<T> &xs, std::size_t n) {
    std::vector<std::vector<T>> out;
    for (std::size_t i = 0; i < xs.size(); i += n) {
        out.emplace_back(xs.begin() + static_cast<std::ptrdiff_t>(i),
                         xs.begin() + static_cast<std::ptrdiff_t>(std::min(i + n, xs.size())));
    }
    return out;
}

// The tape and a copy of its live keys.
class Index {
  public:
    explicit Index(kvtape::Client &store) : store_(store) {
        std::string after;
        for (;;) {
            std::vector<std::pair<std::string, std::int64_t>> got;
            try {
                got = store_.@@scan(«kTape, "", after, kScan»);
            } catch (const kvtape::NotFound &) {
                store_.@@create(«kTape»);
                return;
            }
            for (const auto &[k, v] : got) keys_[k] = v;
            if (static_cast<std::int64_t>(got.size()) < kScan) return;
            after = got.back().first;
        }
    }

    std::string track(Session &s, const std::string &handle) {
        const std::string key = "ath:" + handle;
        if (keys_.contains(key)) return "track " + handle + ": already tracked";
        liftlog::Athlete a;
        try {
            a = s.call([&](liftlog::Client &c, const std::string &t) { return c.@@ll_athlete_find(«t, handle»); });
        } catch (const liftlog::Error &e) {
            return "track " + handle + ": " + kind_of(e);
        }
        Keys want = keys_;
        want[key] = a.id;
        write(want);
        return "track " + handle + ": tracked as " + std::to_string(a.id);
    }

    std::string untrack(const std::string &handle) {
        const std::string key = "ath:" + handle;
        auto it = keys_.find(key);
        if (it == keys_.end()) return "untrack " + handle + ": not tracked";
        Keys want = keys_;
        const auto gone = workouts_of(it->second);
        for (std::int64_t w : gone) forget_workout(want, w);
        want.erase(key);
        write(want);
        return "untrack " + handle + ": removed " + std::to_string(gone.size()) + " workouts";
    }

    std::vector<std::string> refresh(Session &s) {
        std::vector<std::string> out;
        Keys want = keys_;
        std::vector<std::int64_t> read;
        std::vector<std::pair<std::string, std::int64_t>> tracked;
        for (const auto &[k, v] : keys_) {
            if (starts_with(k, "ath:")) tracked.emplace_back(k.substr(4), v);
        }
        for (const auto &[handle, athlete] : tracked) {
            std::vector<liftlog::Workout> listed;
            try {
                listed = list_workouts(s, athlete);
            } catch (const liftlog::Error &e) {
                out.push_back("refresh " + handle + ": " + kind_of(e));
                continue;
            }
            const auto mine = workouts_of(athlete);
            const std::set<std::int64_t> indexed(mine.begin(), mine.end());
            std::set<std::int64_t> seen;
            for (const auto &w : listed) seen.insert(w.id);
            int fresh = 0, changed = 0, gone = 0, kept = 0;
            for (std::int64_t w : indexed) {
                if (!seen.contains(w)) {
                    gone++;
                    forget_workout(want, w);
                }
            }
            for (const auto &w : listed) {
                const std::string id = std::to_string(w.id);
                if (indexed.contains(w.id)) {
                    if (keys_.at("d:" + id) == w.day && keys_.at("n:" + id) == w.sets) {
                        kept++;
                        continue;
                    }
                    changed++;
                } else {
                    fresh++;
                }
                forget_workout(want, w.id);
                want["w:" + id] = athlete;
                want["d:" + id] = w.day;
                want["n:" + id] = w.sets;
                if (w.sets > 0) read.push_back(w.id);
            }
            std::ostringstream line;
            line << "refresh " << handle << ": " << fresh << " new, " << changed << " changed, " << gone << " gone, "
                 << kept << " kept";
            out.push_back(line.str());
        }
        std::sort(read.begin(), read.end());
        std::vector<liftlog::Set> sets;
        for (const auto &ids : chunks(read, kSetBatch)) {
            auto got = s.call([&](liftlog::Client &c, const std::string &t) { return c.@@ll_sets_for_workouts(«t, ids»); });
            sets.insert(sets.end(), got.begin(), got.end());
        }
        std::set<std::int64_t> known, unknown;
        for (const auto &[k, v] : keys_) {
            if (starts_with(k, "ex:")) known.insert(v);
        }
        for (const auto &x : sets) {
            if (!known.contains(x.exercise)) unknown.insert(x.exercise);
        }
        const std::vector<std::int64_t> wanted(unknown.begin(), unknown.end());
        for (const auto &ids : chunks(wanted, kExBatch)) {
            auto got = s.call([&](liftlog::Client &c, const std::string &t) { return c.@@ll_exercises_get_many(«t, ids»); });
            for (const auto &e : got) want["ex:" + e.name] = e.id;
        }
        for (const auto &x : sets) {
            const std::string base = "l:" + std::to_string(x.workout) + ":" + std::to_string(x.exercise) + ":";
            want[base + "s"] += 1;
            want[base + "r"] += x.reps;
            want[base + "v"] += x.grams * x.reps;
            want[base + "t"] = std::max(want[base + "t"], x.grams);
        }
        out.push_back("refresh: " + std::to_string(write(want)) + " writes");
        return out;
    }

    Tables tables() const {
        std::map<std::int64_t, std::string> handles, names;
        for (const auto &[k, v] : keys_) {
            if (starts_with(k, "ath:")) handles[v] = k.substr(4);
            if (starts_with(k, "ex:")) names[v] = k.substr(3);
        }
        std::map<std::int64_t, Row> workouts;
        for (const auto &[k, v] : keys_) {
            if (!starts_with(k, "w:")) continue;
            const std::int64_t w = std::stoll(k.substr(2));
            workouts[w] = Row{{"athlete", name_value(handles[v])},
                              {"workout", int_value(w)},
                              {"day", int_value(keys_.at("d:" + k.substr(2)))},
                              {"sets", int_value(keys_.at("n:" + k.substr(2)))},
                              {"reps", int_value(0)},
                              {"volume", int_value(0)},
                              {"top", int_value(0)}};
        }
        std::map<std::pair<std::int64_t, std::int64_t>, Row> lifts;
        for (const auto &[k, v] : keys_) {
            if (!starts_with(k, "l:")) continue;
            const auto second = k.find(':', 2);
            const auto third = k.find(':', second + 1);
            const std::int64_t w = std::stoll(k.substr(2, second - 2));
            const std::int64_t e = std::stoll(k.substr(second + 1, third - second - 1));
            auto [it, fresh] = lifts.try_emplace({w, e});
            Row &row = it->second;
            if (fresh) {
                const Row &owner = workouts.at(w);
                row = Row{{"athlete", owner.at("athlete")},
                          {"workout", int_value(w)},
                          {"day", owner.at("day")},
                          {"exercise", name_value(names[e])}};
            }
            const char f = k.back();
            const std::string field = f == 's' ? "sets" : f == 'r' ? "reps" : f == 'v' ? "volume" : "top";
            row[field] = int_value(v);
        }
        for (const auto &[id, row] : lifts) {
            Row &owner = workouts.at(id.first);
            owner["reps"].n += row.at("reps").n;
            owner["volume"].n += row.at("volume").n;
            owner["top"].n = std::max(owner["top"].n, row.at("top").n);
        }
        Tables t;
        for (auto &[w, row] : workouts) t.workouts.push_back(std::move(row));
        for (auto &[id, row] : lifts) t.lifts.push_back(std::move(row));
        return t;
    }

  private:
    static std::vector<liftlog::Workout> list_workouts(Session &s, std::int64_t athlete) {
        std::vector<liftlog::Workout> items;
        std::string cursor;
        for (;;) {
            auto [got, next] = s.call([&](liftlog::Client &c, const std::string &t) {
                return c.@@ll_workouts_list(«t, athlete, 0, kLastDay, cursor, kPage»);
            });
            items.insert(items.end(), got.begin(), got.end());
            if (next.empty()) return items;
            cursor = next;
        }
    }

    std::vector<std::int64_t> workouts_of(std::int64_t athlete) const {
        std::vector<std::int64_t> out;
        for (const auto &[k, v] : keys_) {
            if (starts_with(k, "w:") && v == athlete) out.push_back(std::stoll(k.substr(2)));
        }
        return out;
    }

    void forget_workout(Keys &want, std::int64_t w) const {
        const std::string id = std::to_string(w);
        want.erase("w:" + id);
        want.erase("d:" + id);
        want.erase("n:" + id);
        const std::string prefix = "l:" + id + ":";
        for (const auto &[k, v] : keys_) {
            if (starts_with(k, prefix)) want.erase(k);
        }
    }

    // Makes the tape hold want, writing only what differs, in key order.
    int write(const Keys &want) {
        std::set<std::string> all;
        for (const auto &[k, v] : keys_) all.insert(k);
        for (const auto &[k, v] : want) all.insert(k);
        int writes = 0;
        for (const auto &k : all) {
            auto now = want.find(k);
            auto old = keys_.find(k);
            if (now == want.end()) {
                store_.@@remove(«kTape, k»);
            } else if (old == keys_.end() || old->second != now->second) {
                const std::int64_t v = now->second;
                store_.@@put(«kTape, k, v»);
            } else {
                continue;
            }
            writes++;
        }
        keys_ = want;
        return writes;
    }

    kvtape::Client &store_;
    Keys keys_;
};

// A problem with a query, printed as its answer.
struct QueryError {
    std::size_t col;
    std::string problem;
};

enum class Kind { Int, Name, Word, Keyword, Symbol, End };

struct Token {
    Kind kind;
    std::string text;
    std::size_t col;
};

bool is_digit(char ch) { return ch >= '0' && ch <= '9'; }
bool is_word_start(char ch) { return (ch >= 'a' && ch <= 'z') || ch == '_'; }
bool is_word_char(char ch) { return is_word_start(ch) || is_digit(ch); }

std::vector<Token> tokenize(const std::string &line) {
    std::vector<Token> toks;
    const std::size_t n = line.size();
    std::size_t i = 0;
    while (i < n) {
        const char ch = line[i];
        if (ch == ' ') {
            i++;
            continue;
        }
        std::size_t j = i + 1;
        Kind kind = Kind::Symbol;
        if (is_digit(ch)) {
            while (j < n && is_digit(line[j])) j++;
            if (j - i > 15) throw QueryError{i + 1, "bad token"};
            kind = Kind::Int;
        } else if (is_word_start(ch)) {
            while (j < n && is_word_char(line[j])) j++;
            kind = kKeywords.contains(line.substr(i, j - i)) ? Kind::Keyword : Kind::Word;
        } else if (ch == '\'') {
            while (j < n && is_word_char(line[j])) j++;
            if (j >= n || line[j] != '\'' || j - i < 2 || j - i > 25) throw QueryError{i + 1, "bad token"};
            j++;
            kind = Kind::Name;
        } else if (const std::string two = line.substr(i, 2); two == "!=" || two == "<=" || two == ">=") {
            j = i + 2;
        } else if (std::string(",()*+-/%=<>").find(ch) == std::string::npos) {
            throw QueryError{i + 1, "bad token"};
        }
        toks.push_back({kind, line.substr(i, j - i), i + 1});
        i = j;
    }
    toks.push_back({Kind::End, "end", n + 1});
    return toks;
}

enum class Op { Int, Name, Attr, Agg, Minus, Not, Bin };

struct Node {
    Op op;
    std::string text;
    std::int64_t n = 0;
    std::size_t col = 0;
    std::unique_ptr<Node> l, r;
};

using NodePtr = std::unique_ptr<Node>;

NodePtr make(Op op, std::string text, std::size_t col, NodePtr l = nullptr, NodePtr r = nullptr) {
    auto e = std::make_unique<Node>();
    e->op = op;
    e->text = std::move(text);
    e->col = col;
    e->l = std::move(l);
    e->r = std::move(r);
    return e;
}

struct OrderKey {
    NodePtr e;
    bool desc = false;
};

struct Query {
    std::vector<NodePtr> items;
    std::string table;
    NodePtr where;
    std::size_t where_col = 0;
    std::vector<Token> group;
    std::vector<OrderKey> order;
    std::optional<std::int64_t> limit;
};

// Recursive descent. The grammar needs one token of lookahead, so the first
// token no rule accepts is the first one no query can continue with.
class Parser {
  public:
    explicit Parser(std::vector<Token> toks) : toks_(std::move(toks)) {}

    Query query() {
        expect("select");
        Query q;
        q.items.push_back(expr());
        while (at({","})) {
            advance();
            q.items.push_back(expr());
        }
        expect("from");
        if (!at({"workouts", "lifts"})) fail();
        q.table = advance().text;
        if (at({"where"})) {
            q.where_col = advance().col;
            q.where = expr();
        }
        if (at({"group"})) {
            advance();
            expect("by");
            for (;;) {
                if (current().kind != Kind::Word) fail();
                q.group.push_back(advance());
                if (!at({","})) break;
                advance();
            }
        }
        if (at({"order"})) {
            advance();
            expect("by");
            for (;;) {
                OrderKey k{expr()};
                if (at({"asc", "desc"})) k.desc = advance().text == "desc";
                q.order.push_back(std::move(k));
                if (!at({","})) break;
                advance();
            }
        }
        if (at({"limit"})) {
            advance();
            if (current().kind != Kind::Int) fail();
            q.limit = std::stoll(advance().text);
        }
        if (current().kind != Kind::End) fail();
        return q;
    }

  private:
    const Token &current() const { return toks_[pos_]; }

    bool at(std::initializer_list<const char *> texts) const {
        const Token &t = current();
        if (t.kind != Kind::Keyword && t.kind != Kind::Symbol) return false;
        return std::any_of(texts.begin(), texts.end(), [&](const char *x) { return t.text == x; });
    }

    const Token &advance() { return toks_[pos_++]; }

    [[noreturn]] void fail() const {
        const Token &t = current();
        throw QueryError{t.col, "unexpected " + t.text};
    }

    void expect(const char *text) {
        if (!at({text})) fail();
        advance();
    }

    template <class F>
    NodePtr chain(F operand, std::initializer_list<const char *> ops) {
        NodePtr left = operand();
        while (at(ops)) {
            const Token &t = advance();
            std::string op = t.text;
            const std::size_t col = t.col;
            NodePtr right = operand();
            left = make(Op::Bin, op, col, std::move(left), std::move(right));
        }
        return left;
    }

    NodePtr expr() {
        return chain([this] { return conj(); }, {"or"});
    }

    NodePtr conj() {
        return chain([this] { return neg(); }, {"and"});
    }

    NodePtr sum() {
        return chain([this] { return term(); }, {"+", "-"});
    }

    NodePtr neg() {
        if (at({"not"})) {
            const std::size_t col = advance().col;
            return make(Op::Not, "not", col, neg());
        }
        NodePtr left = sum();
        if (!at({"=", "!=", "<", "<=", ">", ">="})) return left;
        const Token &t = advance();
        std::string op = t.text;
        const std::size_t col = t.col;
        NodePtr right = sum();
        return make(Op::Bin, op, col, std::move(left), std::move(right));
    }

    NodePtr term() {
        return chain([this] { return unary(); }, {"*", "/", "%"});
    }

    NodePtr unary() {
        const Token t = current();
        if (at({"-"})) {
            advance();
            return make(Op::Minus, "-", t.col, unary());
        }
        if (t.kind == Kind::Int) {
            advance();
            NodePtr e = make(Op::Int, t.text, t.col);
            e->n = std::stoll(t.text);
            return e;
        }
        if (t.kind == Kind::Name) {
            advance();
            return make(Op::Name, t.text.substr(1, t.text.size() - 2), t.col);
        }
        if (t.kind == Kind::Word) {
            advance();
            return make(Op::Attr, t.text, t.col);
        }
        if (at({"("})) {
            advance();
            NodePtr e = expr();
            expect(")");
            return e;
        }
        if (at({"count"})) {
            advance();
            expect("(");
            expect("*");
            expect(")");
            return make(Op::Agg, "count", t.col);
        }
        if (at({"sum", "min", "max", "avg"})) {
            advance();
            expect("(");
            NodePtr e = expr();
            expect(")");
            return make(Op::Agg, t.text, t.col, std::move(e));
        }
        fail();
    }

    std::vector<Token> toks_;
    std::size_t pos_ = 0;
};

bool has_aggregate(const Node &e) {
    if (e.op == Op::Agg) return true;
    if (e.l && has_aggregate(*e.l)) return true;
    return e.r && has_aggregate(*e.r);
}

enum class Clause { Select, Where, Order };

// The type of an attribute, or "" if the table lacks it.
std::string attr_type(const std::string &table, const std::string &name) {
    if (name == "athlete" || (name == "exercise" && table == "lifts")) return "name";
    static const std::set<std::string> ints = {"workout", "day", "sets", "reps", "volume", "top"};
    return ints.contains(name) ? "int" : "";
}

// Finds a query's first problem.
class Checker {
  public:
    explicit Checker(const Query &q) : q_(q) {
        for (const auto &g : q.group) grouped_.insert(g.text);
        aggregated_ = !q.group.empty() ||
                      std::any_of(q.items.begin(), q.items.end(), [](const NodePtr &e) { return has_aggregate(*e); });
    }

    bool run() const {
        for (const auto &e : q_.items) typed(*e, Clause::Select, false);
        if (q_.where && typed(*q_.where, Clause::Where, false) != "int") throw QueryError{q_.where_col, "type mismatch"};
        for (const auto &g : q_.group) {
            if (attr_type(q_.table, g.text).empty()) throw QueryError{g.col, "unknown attribute " + g.text};
        }
        for (const auto &k : q_.order) typed(*k.e, Clause::Order, false);
        return aggregated_;
    }

  private:
    std::string typed(const Node &e, Clause clause, bool inside) const {
        switch (e.op) {
        case Op::Int:
            return "int";
        case Op::Name:
            return "name";
        case Op::Attr: {
            std::string t = attr_type(q_.table, e.text);
            if (t.empty()) throw QueryError{e.col, "unknown attribute " + e.text};
            if (aggregated_ && clause != Clause::Where && !inside && !grouped_.contains(e.text)) {
                throw QueryError{e.col, "ungrouped attribute " + e.text};
            }
            return t;
        }
        case Op::Agg: {
            const std::string t = e.l ? typed(*e.l, clause, true) : "int";
            if (inside || clause == Clause::Where || (clause == Clause::Order && !aggregated_)) {
                throw QueryError{e.col, "misplaced aggregate"};
            }
            if (t != "int") throw QueryError{e.col, "type mismatch"};
            return "int";
        }
        case Op::Minus:
        case Op::Not:
            if (typed(*e.l, clause, inside) != "int") throw QueryError{e.col, "type mismatch"};
            return "int";
        case Op::Bin:
            break;
        }
        const std::string a = typed(*e.l, clause, inside);
        const std::string b = typed(*e.r, clause, inside);
        const bool bad = kCompare.contains(e.text) ? a != b : (a != "int" || b != "int");
        if (bad) throw QueryError{e.col, "type mismatch"};
        return "int";
    }

    const Query &q_;
    std::set<std::string> grouped_;
    bool aggregated_ = false;
};

std::int64_t divide(std::int64_t a, std::int64_t b) { return b == 0 ? 0 : a / b; }

Value flag(bool b) { return int_value(b ? 1 : 0); }

Value evaluate(const Node &e, const Row *row, const std::vector<const Row *> &group) {
    switch (e.op) {
    case Op::Int:
        return int_value(e.n);
    case Op::Name:
        return name_value(e.text);
    case Op::Attr:
        return row->at(e.text);
    case Op::Agg: {
        if (e.text == "count") return int_value(static_cast<std::int64_t>(group.size()));
        if (group.empty()) return int_value(0);
        std::int64_t total = 0, lo = 0, hi = 0;
        bool first = true;
        for (const Row *r : group) {
            const std::int64_t v = evaluate(*e.l, r, {}).n;
            total += v;
            lo = first ? v : std::min(lo, v);
            hi = first ? v : std::max(hi, v);
            first = false;
        }
        if (e.text == "min") return int_value(lo);
        if (e.text == "max") return int_value(hi);
        if (e.text == "sum") return int_value(total);
        const auto n = static_cast<std::int64_t>(group.size());
        std::int64_t q = total / n;
        if (2 * std::abs(total - q * n) >= n) q += total > 0 ? 1 : -1;
        return int_value(q);
    }
    case Op::Minus:
        return int_value(-evaluate(*e.l, row, group).n);
    case Op::Not:
        return flag(evaluate(*e.l, row, group).n == 0);
    case Op::Bin:
        break;
    }
    const Value a = evaluate(*e.l, row, group);
    const Value b = evaluate(*e.r, row, group);
    const std::string &op = e.text;
    if (op == "and") return flag(a.n != 0 && b.n != 0);
    if (op == "or") return flag(a.n != 0 || b.n != 0);
    if (op == "=") return flag(compare(a, b) == 0);
    if (op == "!=") return flag(compare(a, b) != 0);
    if (op == "<") return flag(compare(a, b) < 0);
    if (op == "<=") return flag(compare(a, b) <= 0);
    if (op == ">") return flag(compare(a, b) > 0);
    if (op == ">=") return flag(compare(a, b) >= 0);
    if (op == "+") return int_value(a.n + b.n);
    if (op == "-") return int_value(a.n - b.n);
    if (op == "*") return int_value(a.n * b.n);
    if (op == "/") return int_value(divide(a.n, b.n));
    return int_value(b.n == 0 ? 0 : a.n % b.n);
}

struct Unit {
    const Row *row = nullptr;
    std::vector<const Row *> group;
};

struct Result {
    std::vector<Value> values, keys;
};

std::vector<std::string> answer(const std::string &line, const Tables &tables) {
    Query q;
    bool aggregated = false;
    try {
        q = Parser(tokenize(line)).query();
        aggregated = Checker(q).run();
    } catch (const QueryError &e) {
        return {"error at " + std::to_string(e.col) + ": " + e.problem};
    }
    const auto &table = q.table == "workouts" ? tables.workouts : tables.lifts;
    std::vector<const Row *> rows;
    for (const Row &r : table) {
        if (!q.where || evaluate(*q.where, &r, {}).n != 0) rows.push_back(&r);
    }
    std::vector<Unit> units;
    if (!aggregated) {
        for (const Row *r : rows) units.push_back({r, {}});
    } else if (q.group.empty()) {
        units.push_back({nullptr, rows});
    } else {
        auto less = [&](const Row *a, const Row *b) {
            for (const auto &g : q.group) {
                const int c = compare(a->at(g.text), b->at(g.text));
                if (c != 0) return c < 0;
            }
            return false;
        };
        std::map<const Row *, std::vector<const Row *>, decltype(less)> groups(less);
        for (const Row *r : rows) groups[r].push_back(r);
        for (auto &[first, members] : groups) units.push_back({first, members});
    }
    std::vector<Result> results;
    for (const auto &u : units) {
        Result res;
        for (const auto &e : q.items) res.values.push_back(evaluate(*e, u.row, u.group));
        for (const auto &k : q.order) res.keys.push_back(evaluate(*k.e, u.row, u.group));
        results.push_back(std::move(res));
    }
    std::stable_sort(results.begin(), results.end(), [&](const Result &a, const Result &b) {
        for (std::size_t i = 0; i < q.order.size(); i++) {
            const int c = compare(a.keys[i], b.keys[i]);
            if (c != 0) return q.order[i].desc ? c > 0 : c < 0;
        }
        return false;
    });
    if (q.limit && static_cast<std::size_t>(*q.limit) < results.size()) {
        results.resize(static_cast<std::size_t>(*q.limit));
    }
    std::vector<std::string> out = {"rows " + std::to_string(results.size())};
    for (const auto &res : results) {
        std::string text;
        for (std::size_t i = 0; i < res.values.size(); i++) text += (i ? " " : "") + text_of(res.values[i]);
        out.push_back(text);
    }
    return out;
}

int run() {
    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);) {
        if (!line.empty()) lines.push_back(line);
    }
    std::istringstream first(lines[0]);
    std::string word, handle, password;
    first >> word >> handle >> password;
    kvtape::Client store = kvtape::connect();
    Index index(store);
    liftlog::Client client = liftlog::connect();
    std::string token;
    try {
        token = client.@@ll_login(«handle, password»);
    } catch (const liftlog::Denied &) {
        std::cout << "login denied\n";
        return 0;
    }
    Session s(client, handle, password, token);
    std::unique_ptr<Tables> tables;
    std::ostringstream out;
    for (std::size_t i = 1; i < lines.size(); i++) {
        std::istringstream words(lines[i]);
        std::string cmd, arg;
        words >> cmd >> arg;
        std::vector<std::string> result;
        if (cmd == "track") {
            result = {index.track(s, arg)};
        } else if (cmd == "untrack") {
            result = {index.untrack(arg)};
        } else if (cmd == "refresh") {
            result = index.refresh(s);
        } else {
            if (!tables) tables = std::make_unique<Tables>(index.tables());
            result = answer(lines[i], *tables);
        }
        if (cmd == "track" || cmd == "untrack" || cmd == "refresh") tables.reset();
        for (const auto &l : result) out << l << "\n";
    }
    std::cout << out.str();
    return 0;
}

}  // namespace

int main() {
    try {
        return run();
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
    } catch (...) {
        std::cerr << "unexpected failure\n";
    }
    return 1;
}
