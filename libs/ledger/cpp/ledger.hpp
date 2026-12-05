// ledger: double-entry books in integer minor units. See ledger.md.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace ledger {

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
struct Unbalanced : Error {
    using Error::Error;
};
struct Closed : Error {
    using Error::Error;
};
struct Retryable : Error {
    using Error::Error;
};

namespace detail {

inline constexpr std::size_t kAccountMax = 48;
inline constexpr std::int64_t kAmountMax = 1000000000;
inline constexpr std::int64_t kRateMax = 1000000;
inline constexpr std::int64_t kScaleMax = 4;
inline constexpr std::size_t kCurrenciesMax = 16;
inline constexpr std::size_t kDraftsMax = 8;
inline constexpr std::size_t kLinesMax = 20;
inline constexpr std::int64_t kPageMax = 100;

using Lines = std::vector<std::pair<std::string, std::int64_t>>;

struct Account {
    std::string kind;
    std::string currency;
    bool closed = false;
};

struct Entry {
    std::int64_t seq = 0;
    std::int64_t date = 0;
    std::string key;
    std::string memo;
    std::int64_t reverses = 0;
    Lines lines;
};

struct Draft {
    std::string memo;
    Lines lines;
};

inline bool lower(char c) { return c >= 'a' && c <= 'z'; }
inline bool digit(char c) { return c >= '0' && c <= '9'; }
inline bool punct(char c) { return c == '_' || c == '.' || c == ':' || c == '-'; }

inline bool valid_code(const std::string &s) {
    return s.size() == 3 && std::all_of(s.begin(), s.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
}

inline bool valid_segment(const std::string &s) {
    return !s.empty() && s.size() <= 16 && lower(s[0]) &&
           std::all_of(s.begin(), s.end(), [](char c) { return lower(c) || digit(c) || c == '_'; });
}

inline bool valid_account(const std::string &s) {
    if (s.size() > kAccountMax) return false;
    std::size_t start = 0;
    for (int n = 1; n <= 4; n++) {
        auto i = s.find(':', start);
        if (!valid_segment(s.substr(start, i == std::string::npos ? std::string::npos : i - start))) return false;
        if (i == std::string::npos) return true;
        start = i + 1;
    }
    return false;
}

inline bool valid_key(const std::string &s) {
    return !s.empty() && s.size() <= 40 && (lower(s[0]) || digit(s[0])) &&
           std::all_of(s.begin(), s.end(), [](char c) { return lower(c) || digit(c) || punct(c); });
}

inline bool valid_memo(const std::string &s) {
    return !s.empty() && s.size() <= 32 && std::all_of(s.begin(), s.end(), [](char c) { return lower(c) || digit(c) || punct(c); });
}

inline bool valid_date(std::int64_t d) {
    auto y = d / 10000, m = d / 100 % 100, day = d % 100;
    return y >= 1900 && y <= 2999 && m >= 1 && m <= 12 && day >= 1 && day <= 31;
}

inline bool valid_period(std::int64_t p) {
    auto y = p / 100, m = p % 100;
    return y >= 1900 && y <= 2999 && m >= 1 && m <= 12;
}

inline void check_code(const std::string &code) {
    if (!valid_code(code)) throw Invalid("bad currency code " + code);
}

inline void check_account(const std::string &name) {
    if (!valid_account(name)) throw Invalid("bad account name " + name);
}

inline void check_limit(std::int64_t limit) {
    if (limit < 1 || limit > kPageMax) throw Invalid("bad limit " + std::to_string(limit));
}

inline void check_amount(std::int64_t amount) {
    if (amount < -kAmountMax || amount > kAmountMax) throw Invalid("bad amount " + std::to_string(amount));
}

inline void check_post_key(const std::string &key) {
    if (!key.empty() && !valid_key(key)) throw Invalid("bad key " + key);
}

inline void check_date(std::int64_t date) {
    if (!valid_date(date)) throw Invalid("bad date " + std::to_string(date));
}

inline void check_period(std::int64_t period) {
    if (!valid_period(period)) throw Invalid("bad period " + std::to_string(period));
}

inline std::string parent_of(const std::string &name) {
    auto i = name.rfind(':');
    return i == std::string::npos ? "" : name.substr(0, i);
}

inline bool starts_with(const std::string &s, const std::string &prefix) { return s.compare(0, prefix.size(), prefix) == 0; }

inline std::int64_t to_int(const std::string &s) { return std::strtoll(s.c_str(), nullptr, 10); }

}  // namespace detail

class Client {
  private:
    std::map<std::string, std::int64_t> currencies_;
    std::map<std::pair<std::string, std::string>, std::pair<std::int64_t, std::int64_t>> rates_;
    std::map<std::string, detail::Account> accounts_;
    std::set<std::int64_t> periods_;
    std::vector<detail::Entry> entries_;
    std::map<std::int64_t, detail::Draft> drafts_;
    std::map<std::int64_t, std::string> faults_;
    std::int64_t attempts_ = 0;
    std::int64_t next_ = 1;
    std::string save_;
    std::int64_t calls_ = 0;

    std::string dump() const {
        std::string out;
        auto add_lines = [&out](const detail::Lines &lines) {
            for (const auto &[a, v] : lines) out += "line " + a + " " + std::to_string(v) + "\n";
        };
        for (const auto &[code, scale] : currencies_) out += "currency " + code + " " + std::to_string(scale) + "\n";
        for (const auto &[k, r] : rates_)
            out += "rate " + k.first + " " + k.second + " " + std::to_string(r.first) + " " + std::to_string(r.second) + "\n";
        for (const auto &[name, a] : accounts_)
            out += "account " + name + " " + a.kind + " " + a.currency + (a.closed ? " closed\n" : " open\n");
        for (auto p : periods_) out += "period " + std::to_string(p) + "\n";
        for (const auto &e : entries_) {
            out += "entry " + std::to_string(e.seq) + " " + std::to_string(e.date) + " " + (e.key.empty() ? "-" : e.key) + " " +
                   e.memo + " " + std::to_string(e.reverses) + "\n";
            add_lines(e.lines);
        }
        for (const auto &[id, d] : drafts_) {
            out += "draft " + std::to_string(id) + " " + d.memo + "\n";
            add_lines(d.lines);
        }
        for (const auto &[n, kind] : faults_) out += "fault " + std::to_string(n) + " " + kind + "\n";
        out += "attempts " + std::to_string(attempts_) + "\n";
        return out;
    }

    void save() const {
        if (!save_.empty()) std::ofstream(save_) << dump() << "calls " << calls_ << "\n";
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

    void need_currency(const std::string &code) const {
        if (!currencies_.count(code)) throw NotFound("no currency " + code);
    }

    detail::Account &account(const std::string &name) {
        auto it = accounts_.find(name);
        if (it == accounts_.end()) throw NotFound("no account " + name);
        return it->second;
    }

    detail::Draft &draft_of(std::int64_t id) {
        auto it = drafts_.find(id);
        if (it == drafts_.end()) throw NotFound("no draft " + std::to_string(id));
        return it->second;
    }

    const detail::Entry &entry_of(std::int64_t seq) const {
        if (seq < 1 || seq > static_cast<std::int64_t>(entries_.size())) throw NotFound("no entry " + std::to_string(seq));
        return entries_[static_cast<std::size_t>(seq - 1)];
    }

    std::int64_t by_key(const std::string &key) const {
        if (key.empty()) return 0;
        for (const auto &e : entries_)
            if (e.key == key) return e.seq;
        return 0;
    }

    std::int64_t find_reversal(std::int64_t seq) const {
        for (const auto &e : entries_)
            if (e.reverses == seq) return e.seq;
        return 0;
    }

    void check_as_of(std::int64_t as_of) const {
        if (as_of < 0 || as_of > static_cast<std::int64_t>(entries_.size())) throw Invalid("bad sequence number " + std::to_string(as_of));
    }

    template <class M>
    std::int64_t sum(std::int64_t as_of, M match) const {
        std::int64_t total = 0;
        for (std::int64_t i = 0; i < as_of; i++)
            for (const auto &[a, v] : entries_[static_cast<std::size_t>(i)].lines)
                if (match(a)) total += v;
        return total;
    }

    void any_closed(const detail::Lines &lines) const {
        for (const auto &l : lines)
            if (accounts_.at(l.first).closed) throw Closed("account " + l.first + " is closed");
    }

    std::pair<std::int64_t, std::int64_t> find_rate(const std::string &base, const std::string &quote) const {
        detail::check_code(base);
        detail::check_code(quote);
        need_currency(base);
        need_currency(quote);
        auto it = rates_.find({base, quote});
        if (it == rates_.end()) throw NotFound("no rate " + base + " " + quote);
        return it->second;
    }

    // The step every write shares: count the attempt, apply any scripted
    // fault, then append the entry. A lost reply still commits, so a retry
    // with the same key finds the entry.
    std::int64_t commit(std::int64_t date, const std::string &key, const std::string &memo, std::int64_t reverses, const detail::Lines &lines,
                        std::int64_t draft) {
        attempts_++;
        auto it = faults_.find(attempts_);
        std::string fault = it == faults_.end() ? "" : it->second;
        if (fault == "fail") throw Retryable("attempt " + std::to_string(attempts_) + " failed");
        auto seq = static_cast<std::int64_t>(entries_.size()) + 1;
        entries_.push_back({seq, date, key, memo, reverses, lines});
        if (draft != 0) drafts_.erase(draft);
        if (fault == "lost") throw Retryable("attempt " + std::to_string(attempts_) + " lost its reply");
        return seq;
    }

  public:
    Client(const std::string &text, std::string save) : save_(std::move(save)) {
        std::istringstream in(text);
        std::string raw;
        // Lines attach to the entry or draft most recently read.
        detail::Lines *lines = nullptr;
        while (std::getline(in, raw)) {
            std::istringstream fs(raw);
            std::vector<std::string> f;
            for (std::string w; fs >> w;) f.push_back(w);
            f.resize(std::max<std::size_t>(f.size(), 6));
            const std::string &op = f[0];
            if (op == "currency") {
                currencies_[f[1]] = detail::to_int(f[2]);
            } else if (op == "rate") {
                rates_[{f[1], f[2]}] = {detail::to_int(f[3]), detail::to_int(f[4])};
            } else if (op == "account") {
                accounts_[f[1]] = {f[2], f[3], f[4] == "closed"};
            } else if (op == "period") {
                periods_.insert(detail::to_int(f[1]));
            } else if (op == "entry") {
                entries_.push_back({detail::to_int(f[1]), detail::to_int(f[2]), f[3] == "-" ? "" : f[3], f[4], detail::to_int(f[5]), {}});
                lines = &entries_.back().lines;
            } else if (op == "draft") {
                auto &d = drafts_[detail::to_int(f[1])];
                d.memo = f[2];
                lines = &d.lines;
            } else if (op == "line") {
                if (lines) lines->emplace_back(f[1], detail::to_int(f[2]));
            } else if (op == "fault") {
                faults_[detail::to_int(f[1])] = f[2];
            } else if (op == "attempts") {
                attempts_ = detail::to_int(f[1]);
            }
        }
        if (!drafts_.empty()) next_ = std::max(next_, drafts_.rbegin()->first + 1);
    }

    // Adds a currency.
    void @@lg_add_currency(«const std::string &code, std::int64_t scale») {
        run([&] {
            detail::check_code(code);
            if (scale < 0 || scale > detail::kScaleMax) throw Invalid("bad scale " + std::to_string(scale));
            if (currencies_.count(code)) throw Conflict("currency " + code + " exists");
            if (currencies_.size() >= detail::kCurrenciesMax) throw Conflict("too many currencies");
            currencies_[code] = scale;
            return 0;
        });
    }

    // Returns a currency's scale.
    std::int64_t @@lg_currency_scale(«const std::string &code») {
        return run([&] {
            detail::check_code(code);
            need_currency(code);
            return currencies_.at(code);
        });
    }

    // Every currency code, ascending.
    std::vector<std::string> @@lg_currencies() {
        return run([&] {
            std::vector<std::string> out;
            for (const auto &kv : currencies_) out.push_back(kv.first);
            return out;
        });
    }

    // Removes a currency no account or rate uses.
    void @@lg_drop_currency(«const std::string &code») {
        run([&] {
            detail::check_code(code);
            need_currency(code);
            for (const auto &kv : accounts_)
                if (kv.second.currency == code) throw Conflict("currency " + code + " has accounts");
            for (const auto &kv : rates_)
                if (kv.first.first == code || kv.first.second == code) throw Conflict("currency " + code + " has rates");
            currencies_.erase(code);
            return 0;
        });
    }

    // Sets the rate from base to quote.
    void @@lg_set_rate(«const std::string &base, const std::string &quote, std::int64_t num, std::int64_t den») {
        run([&] {
            detail::check_code(base);
            detail::check_code(quote);
            if (base == quote) throw Invalid("a rate needs two currencies");
            for (auto v : {num, den})
                if (v < 1 || v > detail::kRateMax) throw Invalid("bad rate term " + std::to_string(v));
            need_currency(base);
            need_currency(quote);
            rates_[{base, quote}] = {num, den};
            return 0;
        });
    }

    // The rate from base to quote as (num, den).
    std::pair<std::int64_t, std::int64_t> @@lg_rate(«const std::string &base, const std::string &quote») {
        return run([&] { return find_rate(base, quote); });
    }

    // Removes the rate from base to quote.
    void @@lg_drop_rate(«const std::string &base, const std::string &quote») {
        run([&] {
            find_rate(base, quote);
            rates_.erase({base, quote});
            return 0;
        });
    }

    // Converts an amount from base to quote, rounding half to even.
    std::int64_t @@lg_convert(«const std::string &base, const std::string &quote, std::int64_t amount») {
        return run([&] {
            detail::check_code(base);
            detail::check_code(quote);
            detail::check_amount(amount);
            need_currency(base);
            need_currency(quote);
            if (base == quote) return amount;
            auto [n, d] = find_rate(base, quote);
            auto p = (amount < 0 ? -amount : amount) * n;
            auto q = p / d, r = p % d;
            if (2 * r > d || (2 * r == d && q % 2 == 1)) q++;
            return amount < 0 ? -q : q;
        });
    }

    // Opens an account.
    void @@lg_open_account(«const std::string &name, const std::string &kind, const std::string &currency») {
        run([&] {
            detail::check_account(name);
            if (kind != "asset" && kind != "liability" && kind != "equity" && kind != "income" && kind != "expense")
                throw Invalid("bad account type " + kind);
            detail::check_code(currency);
            need_currency(currency);
            auto parent = detail::parent_of(name);
            if (!parent.empty()) account(parent);
            if (accounts_.count(name)) throw Conflict("account " + name + " exists");
            if (!parent.empty()) {
                const auto &p = accounts_.at(parent);
                if (p.kind != kind || p.currency != currency) throw Conflict("account " + name + " differs from its parent");
                if (p.closed) throw Closed("account " + parent + " is closed");
            }
            accounts_[name] = {kind, currency, false};
            return 0;
        });
    }

    // An account's type.
    std::string @@lg_account_type(«const std::string &name») {
        return run([&] {
            detail::check_account(name);
            return account(name).kind;
        });
    }

    // An account's currency code.
    std::string @@lg_account_currency(«const std::string &name») {
        return run([&] {
            detail::check_account(name);
            return account(name).currency;
        });
    }

    // Whether an account exists, open or closed.
    bool @@lg_account_exists(«const std::string &name») {
        return run([&] {
            detail::check_account(name);
            return accounts_.count(name) > 0;
        });
    }

    // Whether an account is closed.
    bool @@lg_account_closed(«const std::string &name») {
        return run([&] {
            detail::check_account(name);
            return account(name).closed;
        });
    }

    // Closes an account with a zero balance and no open account below it.
    void @@lg_close_account(«const std::string &name») {
        run([&] {
            detail::check_account(name);
            auto &a = account(name);
            if (a.closed) throw Conflict("account " + name + " is already closed");
            if (sum(static_cast<std::int64_t>(entries_.size()), [&](const std::string &x) { return x == name; }) != 0)
                throw Conflict("account " + name + " has a balance");
            for (const auto &kv : accounts_)
                if (detail::starts_with(kv.first, name + ":") && !kv.second.closed) throw Conflict("account " + name + " has open children");
            a.closed = true;
            return 0;
        });
    }

    // Reopens a closed account.
    void @@lg_reopen_account(«const std::string &name») {
        run([&] {
            detail::check_account(name);
            auto &a = account(name);
            if (!a.closed) throw Conflict("account " + name + " is open");
            auto parent = detail::parent_of(name);
            if (!parent.empty() && accounts_.at(parent).closed) throw Closed("account " + parent + " is closed");
            a.closed = false;
            return 0;
        });
    }

    // The accounts directly below parent ("" for the top level), ascending, paged.
    std::vector<std::string> @@lg_children(«const std::string &parent, const std::string &after, std::int64_t limit») {
        return run([&] {
            if (!parent.empty()) detail::check_account(parent);
            detail::check_limit(limit);
            if (!parent.empty()) account(parent);
            std::string prefix = parent.empty() ? "" : parent + ":";
            auto depth = parent.empty() ? 0 : std::count(parent.begin(), parent.end(), ':') + 1;
            std::vector<std::string> out;
            for (const auto &kv : accounts_) {
                const auto &n = kv.first;
                if (static_cast<std::int64_t>(out.size()) < limit && detail::starts_with(n, prefix) &&
                    std::count(n.begin(), n.end(), ':') == depth && n > after)
                    out.push_back(n);
            }
            return out;
        });
    }

    // Every account name, ascending, paged.
    std::vector<std::string> @@lg_accounts(«const std::string &after, std::int64_t limit») {
        return run([&] {
            detail::check_limit(limit);
            std::vector<std::string> out;
            for (const auto &kv : accounts_)
                if (static_cast<std::int64_t>(out.size()) < limit && kv.first > after) out.push_back(kv.first);
            return out;
        });
    }

    // Opens an empty draft and returns its number.
    std::int64_t @@lg_new_draft(«const std::string &memo») {
        return run([&] {
            if (!detail::valid_memo(memo)) throw Invalid("bad memo " + memo);
            if (drafts_.size() >= detail::kDraftsMax) throw Conflict("too many open drafts");
            auto id = next_++;
            drafts_[id] = {memo, {}};
            return id;
        });
    }

    // Adds a line to a draft.
    void @@lg_draft_add(«std::int64_t draft, const std::string &account_name, std::int64_t amount») {
        run([&] {
            detail::check_account(account_name);
            detail::check_amount(amount);
            if (amount == 0) throw Invalid("a line needs a nonzero amount");
            auto &d = draft_of(draft);
            if (account(account_name).closed) throw Closed("account " + account_name + " is closed");
            for (const auto &l : d.lines)
                if (l.first == account_name) throw Conflict("account " + account_name + " is already on the draft");
            if (d.lines.size() >= detail::kLinesMax) throw Conflict("the draft is full");
            d.lines.emplace_back(account_name, amount);
            return 0;
        });
    }

    // Removes an account's line from a draft.
    void @@lg_draft_remove(«std::int64_t draft, const std::string &account_name») {
        run([&] {
            detail::check_account(account_name);
            auto &d = draft_of(draft);
            auto it = std::find_if(d.lines.begin(), d.lines.end(), [&](const auto &l) { return l.first == account_name; });
            if (it == d.lines.end()) throw NotFound("account " + account_name + " is not on the draft");
            d.lines.erase(it);
            return 0;
        });
    }

    // A draft's lines in order.
    std::vector<std::pair<std::string, std::int64_t>> @@lg_draft_lines(«std::int64_t draft») {
        return run([&] { return draft_of(draft).lines; });
    }

    // The sum of a draft's lines in a currency.
    std::int64_t @@lg_draft_imbalance(«std::int64_t draft, const std::string &currency») {
        return run([&] {
            detail::check_code(currency);
            auto &d = draft_of(draft);
            need_currency(currency);
            std::int64_t total = 0;
            for (const auto &[a, v] : d.lines)
                if (accounts_.at(a).currency == currency) total += v;
            return total;
        });
    }

    // Discards a draft.
    void @@lg_draft_discard(«std::int64_t draft») {
        run([&] {
            draft_of(draft);
            drafts_.erase(draft);
            return 0;
        });
    }

    // The open draft numbers, ascending.
    std::vector<std::int64_t> @@lg_drafts() {
        return run([&] {
            std::vector<std::int64_t> out;
            for (const auto &kv : drafts_) out.push_back(kv.first);
            return out;
        });
    }

    // Posts a draft as the next entry and returns its sequence number.
    std::int64_t @@lg_post(«std::int64_t draft, const std::string &key, std::int64_t date») {
        return run([&] {
            detail::check_post_key(key);
            detail::check_date(date);
            if (auto seen = by_key(key)) return seen;
            auto &d = draft_of(draft);
            if (periods_.count(date / 100)) throw Closed("period " + std::to_string(date / 100) + " is closed");
            if (d.lines.size() < 2) throw Invalid("an entry needs two lines");
            any_closed(d.lines);
            std::map<std::string, std::int64_t> totals;
            for (const auto &[a, v] : d.lines) totals[accounts_.at(a).currency] += v;
            for (const auto &kv : totals)
                if (kv.second != 0) throw Unbalanced("the lines do not sum to zero in every currency");
            auto memo = d.memo;
            auto lines = d.lines;
            return commit(date, key, memo, 0, lines, draft);
        });
    }

    // Posts the reversal of an entry and returns its sequence number.
    std::int64_t @@lg_reverse(«std::int64_t seq, const std::string &key, std::int64_t date») {
        return run([&] {
            detail::check_post_key(key);
            detail::check_date(date);
            if (auto seen = by_key(key)) return seen;
            const auto &e = entry_of(seq);
            if (date < e.date) throw Invalid("a reversal cannot predate its entry");
            if (periods_.count(date / 100)) throw Closed("period " + std::to_string(date / 100) + " is closed");
            if (find_reversal(seq)) throw Conflict("entry " + std::to_string(seq) + " is already reversed");
            any_closed(e.lines);
            auto memo = e.memo;
            detail::Lines lines;
            for (const auto &[a, v] : e.lines) lines.emplace_back(a, -v);
            return commit(date, key, memo, seq, lines, 0);
        });
    }

    // The sequence number of the entry with a key.
    std::int64_t @@lg_entry_by_key(«const std::string &key») {
        return run([&] {
            if (!detail::valid_key(key)) throw Invalid("bad key " + key);
            auto seq = by_key(key);
            if (!seq) throw NotFound("no entry with key " + key);
            return seq;
        });
    }

    // An entry's date.
    std::int64_t @@lg_entry_date(«std::int64_t seq») {
        return run([&] { return entry_of(seq).date; });
    }

    // An entry's memo.
    std::string @@lg_entry_memo(«std::int64_t seq») {
        return run([&] { return entry_of(seq).memo; });
    }

    // An entry's key, or "" if it has none.
    std::string @@lg_entry_key(«std::int64_t seq») {
        return run([&] { return entry_of(seq).key; });
    }

    // An entry's lines in order.
    std::vector<std::pair<std::string, std::int64_t>> @@lg_entry_lines(«std::int64_t seq») {
        return run([&] { return entry_of(seq).lines; });
    }

    // The entry this one reverses, or 0.
    std::int64_t @@lg_entry_reverses(«std::int64_t seq») {
        return run([&] { return entry_of(seq).reverses; });
    }

    // The entry that reverses this one, or 0.
    std::int64_t @@lg_entry_reversed_by(«std::int64_t seq») {
        return run([&] {
            entry_of(seq);
            return find_reversal(seq);
        });
    }

    // The last sequence number, or 0.
    std::int64_t @@lg_last_seq() {
        return run([&] { return static_cast<std::int64_t>(entries_.size()); });
    }

    // Sequence numbers after `after` of entries dated first to last, ascending.
    std::vector<std::int64_t> @@lg_entries_dated(«std::int64_t first, std::int64_t last, std::int64_t after, std::int64_t limit») {
        return run([&] {
            detail::check_date(first);
            detail::check_date(last);
            if (first > last) throw Invalid("first date after last");
            detail::check_limit(limit);
            std::vector<std::int64_t> out;
            for (const auto &e : entries_)
                if (static_cast<std::int64_t>(out.size()) < limit && e.seq > after && first <= e.date && e.date <= last) out.push_back(e.seq);
            return out;
        });
    }

    // Keys with a prefix that sort after `after`, ascending, with their sequence numbers.
    std::vector<std::pair<std::string, std::int64_t>> @@lg_keys(«const std::string &prefix, const std::string &after, std::int64_t limit») {
        return run([&] {
            detail::check_limit(limit);
            std::vector<std::pair<std::string, std::int64_t>> out;
            for (const auto &e : entries_)
                if (!e.key.empty() && detail::starts_with(e.key, prefix) && e.key > after) out.emplace_back(e.key, e.seq);
            std::sort(out.begin(), out.end());
            if (static_cast<std::int64_t>(out.size()) > limit) out.resize(static_cast<std::size_t>(limit));
            return out;
        });
    }

    // The sum of an account's own lines in entries 1 to as_of.
    std::int64_t @@lg_balance(«const std::string &account_name, std::int64_t as_of») {
        return run([&] {
            detail::check_account(account_name);
            check_as_of(as_of);
            account(account_name);
            return sum(as_of, [&](const std::string &a) { return a == account_name; });
        });
    }

    // The sum over an account and every account below it in entries 1 to as_of.
    std::int64_t @@lg_rollup(«const std::string &account_name, std::int64_t as_of») {
        return run([&] {
            detail::check_account(account_name);
            check_as_of(as_of);
            account(account_name);
            auto below = account_name + ":";
            return sum(as_of, [&](const std::string &a) { return a == account_name || detail::starts_with(a, below); });
        });
    }

    // An account's own lines after sequence number `after`, as (seq, amount).
    std::vector<std::pair<std::int64_t, std::int64_t>> @@lg_register(«const std::string &account_name, std::int64_t after, std::int64_t limit») {
        return run([&] {
            detail::check_account(account_name);
            detail::check_limit(limit);
            account(account_name);
            std::vector<std::pair<std::int64_t, std::int64_t>> out;
            for (const auto &e : entries_)
                for (const auto &[a, v] : e.lines)
                    if (static_cast<std::int64_t>(out.size()) < limit && e.seq > after && a == account_name) out.emplace_back(e.seq, v);
            return out;
        });
    }

    // Closes a period.
    void @@lg_close_period(«std::int64_t period») {
        run([&] {
            detail::check_period(period);
            if (!periods_.insert(period).second) throw Conflict("period " + std::to_string(period) + " is already closed");
            return 0;
        });
    }

    // Reopens a closed period.
    void @@lg_reopen_period(«std::int64_t period») {
        run([&] {
            detail::check_period(period);
            if (!periods_.erase(period)) throw Conflict("period " + std::to_string(period) + " is open");
            return 0;
        });
    }

    // Whether a period is closed.
    bool @@lg_period_closed(«std::int64_t period») {
        return run([&] {
            detail::check_period(period);
            return periods_.count(period) > 0;
        });
    }

    // Closed periods after `after`, ascending, paged.
    std::vector<std::int64_t> @@lg_closed_periods(«std::int64_t after, std::int64_t limit») {
        return run([&] {
            detail::check_limit(limit);
            std::vector<std::int64_t> out;
            for (auto p : periods_)
                if (static_cast<std::int64_t>(out.size()) < limit && p > after) out.push_back(p);
            return out;
        });
    }
};

// Loads the store. Not counted as a call.
inline Client connect() {
    std::ifstream in("ledger_fixture.txt");
    std::stringstream ss;
    ss << in.rdbuf();
    return Client(ss.str(), "ledger_state.txt");
}

}  // namespace ledger
