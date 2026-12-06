// A ledger that replays account commands from stdin. Money is int64 cents throughout.
#include <algorithm>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {

constexpr std::int64_t kCap = 10'000'000'000;
constexpr std::size_t kMaxSplit = 10;
constexpr std::int64_t kMaxBasisPoints = 1000;
constexpr std::int64_t kBasis = 10'000;
constexpr std::string_view kBase = "USD";
// Rates are kept in millionths of a USD per unit.
constexpr std::int64_t kRateOne = 1'000'000;
constexpr std::int64_t kMinRate = 10'000;
constexpr std::int64_t kMaxRate = 100'000'000;

// The command's shape is wrong; reported before anything else is checked.
struct BadCommand : std::runtime_error {
    BadCommand() : std::runtime_error("bad command") {}
};

// A well-formed command that cannot be carried out.
struct CommandError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Rounds num / den (den > 0) to the nearest integer, ties to even.
std::int64_t round_half_even(std::int64_t num, std::int64_t den) {
    // Division truncates toward zero; shift to floor so the remainder is never negative.
    std::int64_t q = num / den, r = num % den;
    if (r < 0) {
        --q;
        r += den;
    }
    if (2 * r > den || (2 * r == den && q % 2 != 0)) ++q;
    return q;
}

std::string money(std::int64_t cents, bool with_sign = false) {
    std::string sign = cents < 0 ? "-" : (with_sign && cents > 0 ? "+" : "");
    std::int64_t abs = cents < 0 ? -cents : cents;
    std::string part = std::to_string(abs % 100);
    if (part.size() < 2) part.insert(0, "0");
    return sign + std::to_string(abs / 100) + "." + part;
}

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool digits(std::string_view s, std::size_t max_len) {
    return !s.empty() && s.size() <= max_len && std::all_of(s.begin(), s.end(), is_digit) &&
           (s.size() == 1 || s.front() != '0');
}

std::int64_t to_int(std::string_view s) {
    std::int64_t v = 0;
    for (char c : s) v = v * 10 + (c - '0');
    return v;
}

const std::string &parse_name(const std::string &s) {
    bool ok = !s.empty() && s.size() <= 16 && s.front() >= 'a' && s.front() <= 'z' &&
              std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || is_digit(c) || c == '_'; });
    if (!ok) throw BadCommand();
    return s;
}

std::int64_t parse_amount(std::string_view s, bool allow_zero = false) {
    std::size_t dot = s.find('.');
    std::string_view whole = s.substr(0, dot);
    std::int64_t cents = 0;
    if (!digits(whole, 9)) throw BadCommand();
    cents = to_int(whole) * 100;
    if (dot != std::string_view::npos) {
        std::string_view part = s.substr(dot + 1);
        if (part.size() != 2 || !is_digit(part[0]) || !is_digit(part[1])) throw BadCommand();
        cents += to_int(part);
    }
    if (cents > kCap || (cents == 0 && !allow_zero)) throw BadCommand();
    return cents;
}

bool is_currency(std::string_view s) {
    return s.size() == 3 && std::all_of(s.begin(), s.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
}

const std::string &parse_currency(const std::string &s) {
    if (!is_currency(s)) throw BadCommand();
    return s;
}

std::int64_t parse_rate(std::string_view s) {
    std::size_t dot = s.find('.');
    std::string_view whole = s.substr(0, dot);
    if (!digits(whole, 3)) throw BadCommand();
    std::int64_t rate = to_int(whole) * kRateOne;
    if (dot != std::string_view::npos) {
        std::string_view frac = s.substr(dot + 1);
        if (frac.empty() || frac.size() > 6 || !std::all_of(frac.begin(), frac.end(), is_digit)) throw BadCommand();
        std::int64_t scale = kRateOne;
        for (char c : frac) rate += (c - '0') * (scale /= 10);
    }
    if (rate < kMinRate || rate > kMaxRate) throw BadCommand();
    return rate;
}

std::int64_t parse_count(std::string_view s) {
    if (s == "0" || !digits(s, 9)) throw BadCommand();
    return to_int(s);
}

std::int64_t parse_basis_points(std::string_view s) {
    bool negative = !s.empty() && s.front() == '-';
    std::string_view body = negative ? s.substr(1) : s;
    if (!digits(body, 4) || s == "-0") throw BadCommand();
    std::int64_t v = to_int(body);
    if (v > kMaxBasisPoints) throw BadCommand();
    return negative ? -v : v;
}

using Args = std::vector<std::string>;

void arity(const Args &args, std::size_t low, std::size_t high) {
    if (args.size() < low || args.size() > high) throw BadCommand();
}

void arity(const Args &args, std::size_t exactly) { arity(args, exactly, exactly); }

struct Entry {
    int line;
    std::string kind;
    std::int64_t cents;
};

struct Account {
    std::string currency{kBase};
    std::int64_t limit = 0;
    std::int64_t balance = 0;
    std::int64_t held = 0;
    int holds = 0;
    bool frozen = false;
    std::vector<Entry> history;

    std::int64_t available() const { return balance - held; }

    // What lines about the account end with: its currency, unless that is the base.
    std::string suffix() const { return currency == kBase ? "" : " " + currency; }

    void check_active() const {
        if (frozen) throw CommandError("account frozen");
    }

    void check_debit(std::int64_t cents) const {
        if (available() - cents < -limit) throw CommandError("insufficient funds");
    }

    void check_credit(std::int64_t cents) const {
        if (balance + cents > kCap) throw CommandError("limit exceeded");
    }

    void post(int line, const std::string &kind, std::int64_t cents) {
        balance += cents;
        history.push_back({line, kind, cents});
    }
};

struct Hold {
    std::string account;
    std::int64_t cents;
};

class Ledger {
  public:
    Ledger() {
        commands_ = {
            {"open", [this](int, const Args &a) { open(a); }},
            {"close", [this](int, const Args &a) { close(a); }},
            {"deposit", [this](int line, const Args &a) { deposit(line, a); }},
            {"withdraw", [this](int line, const Args &a) { withdraw(line, a); }},
            {"transfer", [this](int line, const Args &a) { transfer(line, a); }},
            {"split", [this](int line, const Args &a) { split(line, a); }},
            {"interest", [this](int line, const Args &a) { interest(line, a); }},
            {"accrue", [this](int line, const Args &a) { accrue(line, a); }},
            {"hold", [this](int, const Args &a) { hold(a); }},
            {"release", [this](int, const Args &a) { drop_hold(find_hold(a)); }},
            {"capture", [this](int line, const Args &a) { capture(line, a); }},
            {"limit", [this](int, const Args &a) { set_limit(a); }},
            {"rename", [this](int, const Args &a) { rename(a); }},
            {"freeze", [this](int, const Args &a) { named(a).frozen = true; }},
            {"unfreeze", [this](int, const Args &a) { named(a).frozen = false; }},
            {"show", [this](int, const Args &a) { show(a); }},
            {"holds", [this](int, const Args &a) { list_holds(a); }},
            {"history", [this](int, const Args &a) { history(a); }},
            {"top", [this](int, const Args &a) { top(a); }},
            {"rate", [this](int, const Args &a) { set_rate(a); }},
            {"report", [this](int, const Args &a) { report(a); }},
        };
        rates_[std::string(kBase)] = kRateOne;
    }

    void run(int line, const std::string &text) {
        Args fields;
        for (std::size_t at = 0; (at = text.find_first_not_of(" \t", at)) != std::string::npos;) {
            std::size_t end = text.find_first_of(" \t", at);
            fields.push_back(text.substr(at, end - at));
            at = end;
        }
        if (fields.empty() || fields.front().front() == '#') return;
        try {
            auto command = commands_.find(fields.front());
            if (command == commands_.end()) throw BadCommand();
            command->second(line, Args(fields.begin() + 1, fields.end()));
        } catch (const BadCommand &err) {
            emit("error ", line, ": ", err.what());
        } catch (const CommandError &err) {
            emit("error ", line, ": ", err.what());
        }
    }

    std::vector<std::string> finish() {
        std::int64_t held = 0;
        for (const auto &[name, account] : accounts_) emit(name, ' ', money(account.balance), account.suffix());
        for (const auto &[id, hold] : holds_) {
            held += convert(hold.cents, accounts_.at(hold.account).currency, std::string(kBase));
        }
        emit("holds ", holds_.size(), ' ', money(held));
        emit("total ", money(total_in(std::string(kBase))));
        return std::move(out_);
    }

  private:
    static void append(std::string &line, std::string_view text) { line += text; }
    static void append(std::string &line, char c) { line += c; }
    static void append(std::string &line, std::integral auto n) { line += std::to_string(n); }

    // Building lines by hand rather than with streams keeps the sanitizer build fast.
    template <typename... Parts> void emit(const Parts &...parts) {
        std::string line;
        (append(line, parts), ...);
        out_.push_back(std::move(line));
    }

    // Converts cents between currencies at the current rates; both must have one.
    std::int64_t convert(std::int64_t cents, const std::string &from, const std::string &to) const {
        if (from == to) return cents;
        return round_half_even(cents * rates_.at(from), rates_.at(to));
    }

    std::int64_t total_in(const std::string &currency) const {
        std::int64_t total = 0;
        for (const auto &[name, a] : accounts_) total += convert(a.balance, a.currency, currency);
        return total;
    }

    void known_currency(const std::string &currency) const {
        if (!rates_.contains(currency)) throw CommandError("unknown currency");
    }

    Account &account(const std::string &name) {
        auto it = accounts_.find(name);
        if (it == accounts_.end()) throw CommandError("unknown account");
        return it->second;
    }

    // The single-name shape shared by several commands.
    Account &named(const Args &args) {
        arity(args, 1);
        return account(parse_name(args[0]));
    }

    void open(const Args &args) {
        arity(args, 1, 3);
        const std::string &name = parse_name(args[0]);
        std::size_t rest = 1;
        std::string currency(kBase);
        if (args.size() > 1 && is_currency(args[1])) currency = args[rest++];
        if (args.size() - rest > 1) throw BadCommand();
        std::int64_t limit = args.size() - rest == 1 ? parse_amount(args[rest], true) : 0;
        if (accounts_.contains(name)) throw CommandError("account exists");
        known_currency(currency);
        Account &a = accounts_[name];
        a.currency = currency;
        a.limit = limit;
    }

    void close(const Args &args) {
        Account &a = named(args);
        if (a.balance != 0) throw CommandError("balance not zero");
        if (a.holds > 0) throw CommandError("holds pending");
        accounts_.erase(args[0]);
    }

    void deposit(int line, const Args &args) {
        arity(args, 2);
        const std::string &name = parse_name(args[0]);
        std::int64_t cents = parse_amount(args[1]);
        Account &a = account(name);
        a.check_active();
        a.check_credit(cents);
        a.post(line, "deposit", cents);
    }

    void withdraw(int line, const Args &args) {
        arity(args, 2);
        const std::string &name = parse_name(args[0]);
        std::int64_t cents = parse_amount(args[1]);
        Account &a = account(name);
        a.check_active();
        a.check_debit(cents);
        a.post(line, "withdraw", -cents);
    }

    void transfer(int line, const Args &args) {
        arity(args, 3);
        const std::string &from = parse_name(args[0]);
        const std::string &to = parse_name(args[1]);
        std::int64_t cents = parse_amount(args[2]);
        Account &source = account(from);
        Account &target = account(to);
        if (from == to) throw CommandError("same account");
        source.check_active();
        target.check_active();
        source.check_debit(cents);
        std::int64_t received = convert(cents, source.currency, target.currency);
        if (received == 0) throw CommandError("amount too small");
        target.check_credit(received);
        source.post(line, "transfer", -cents);
        target.post(line, "transfer", received);
    }

    void split(int line, const Args &args) {
        arity(args, 3, kMaxSplit + 2);
        const std::string &from = parse_name(args[0]);
        std::int64_t cents = parse_amount(args[1]);
        Args names(args.begin() + 2, args.end());
        for (const auto &n : names) parse_name(n);
        Account &source = account(from);
        std::vector<Account *> targets;
        for (const auto &n : names) targets.push_back(&account(n));
        if (std::find(names.begin(), names.end(), from) != names.end()) throw CommandError("same account");
        if (std::set<std::string>(names.begin(), names.end()).size() != names.size()) {
            throw CommandError("duplicate account");
        }
        source.check_active();
        for (Account *t : targets) t->check_active();
        source.check_debit(cents);
        auto k = static_cast<std::int64_t>(targets.size());
        std::vector<std::int64_t> shares;
        for (std::int64_t i = 0; i < k; ++i) {
            Account &target = *targets[static_cast<std::size_t>(i)];
            shares.push_back(convert(cents / k + (i < cents % k ? 1 : 0), source.currency, target.currency));
            if (shares.back() == 0) throw CommandError("amount too small");
        }
        for (std::size_t i = 0; i < targets.size(); ++i) targets[i]->check_credit(shares[i]);
        source.post(line, "split", -cents);
        for (std::size_t i = 0; i < targets.size(); ++i) targets[i]->post(line, "split", shares[i]);
    }

    void add_interest(int line, const std::string &name, Account &a, std::int64_t basis_points) {
        std::int64_t delta = round_half_even(a.balance * basis_points, kBasis);
        std::int64_t next = a.balance + delta;
        if (next > kCap || next < -kCap) throw CommandError("limit exceeded");
        if (delta != 0) a.post(line, "interest", delta);
        emit("interest ", name, ' ', money(delta, true), a.suffix());
    }

    void interest(int line, const Args &args) {
        arity(args, 2);
        const std::string &name = parse_name(args[0]);
        std::int64_t basis_points = parse_basis_points(args[1]);
        Account &a = account(name);
        a.check_active();
        add_interest(line, name, a, basis_points);
    }

    void accrue(int line, const Args &args) {
        arity(args, 1);
        std::int64_t basis_points = parse_basis_points(args[0]);
        for (auto &[name, a] : accounts_) {
            if (a.frozen) continue;
            try {
                add_interest(line, name, a, basis_points);
            } catch (const CommandError &) {
                // An account whose balance would leave the range is skipped, not an error.
            }
        }
    }

    void hold(const Args &args) {
        arity(args, 2);
        const std::string &name = parse_name(args[0]);
        std::int64_t cents = parse_amount(args[1]);
        Account &a = account(name);
        a.check_active();
        a.check_debit(cents);
        a.held += cents;
        ++a.holds;
        holds_[next_hold_] = Hold{name, cents};
        emit("hold ", next_hold_++);
    }

    std::map<std::int64_t, Hold>::iterator find_hold(const Args &args) {
        arity(args, 1);
        auto it = holds_.find(parse_count(args[0]));
        if (it == holds_.end()) throw CommandError("unknown hold");
        return it;
    }

    void drop_hold(std::map<std::int64_t, Hold>::iterator it) {
        Account &a = accounts_.at(it->second.account);
        a.held -= it->second.cents;
        --a.holds;
        holds_.erase(it);
    }

    void capture(int line, const Args &args) {
        auto it = find_hold(args);
        Account &a = accounts_.at(it->second.account);
        std::int64_t cents = it->second.cents;
        a.check_active();
        if (a.balance - cents < -kCap) throw CommandError("limit exceeded");
        drop_hold(it);
        a.post(line, "capture", -cents);
    }

    void set_limit(const Args &args) {
        arity(args, 2);
        const std::string &name = parse_name(args[0]);
        std::int64_t limit = parse_amount(args[1], true);
        account(name).limit = limit;
    }

    void rename(const Args &args) {
        arity(args, 2);
        const std::string &from = parse_name(args[0]);
        const std::string &to = parse_name(args[1]);
        account(from);
        if (accounts_.contains(to)) throw CommandError("account exists");
        auto node = accounts_.extract(from);
        node.key() = to;
        accounts_.insert(std::move(node));
        // Holds name their account, so they must follow it.
        for (auto &[id, hold] : holds_) {
            if (hold.account == from) hold.account = to;
        }
    }

    void show(const Args &args) {
        const Account &a = named(args);
        emit(args[0], " balance=", money(a.balance), " available=", money(a.available()), " limit=", money(a.limit),
             " holds=", a.holds, a.frozen ? " frozen" : "", a.suffix());
    }

    void list_holds(const Args &args) {
        const Account &a = named(args);
        bool any = false;
        for (const auto &[id, hold] : holds_) {
            if (hold.account != args[0]) continue;
            any = true;
            emit(args[0], " hold ", id, ' ', money(hold.cents), a.suffix());
        }
        if (!any) emit(args[0], " no holds");
    }

    void history(const Args &args) {
        arity(args, 2);
        const std::string &name = parse_name(args[0]);
        std::int64_t count = parse_count(args[1]);
        const Account &a = account(name);
        if (a.history.empty()) emit(name, " no history");
        std::int64_t shown = 0;
        for (auto it = a.history.rbegin(); it != a.history.rend() && shown < count; ++it, ++shown) {
            emit(name, ' ', it->line, ' ', it->kind, ' ', money(it->cents, true), a.suffix());
        }
    }

    void top(const Args &args) {
        arity(args, 1);
        std::int64_t count = parse_count(args[0]);
        struct Ranked {
            std::string name;
            const Account *account;
            std::int64_t value;
        };
        std::vector<Ranked> ranked;
        for (const auto &[name, a] : accounts_) {
            ranked.push_back({name, &a, convert(a.balance, a.currency, std::string(kBase))});
        }
        // The map yields names in order and the sort is stable, so ties stay in name order.
        std::stable_sort(ranked.begin(), ranked.end(), [](const auto &x, const auto &y) { return x.value > y.value; });
        for (std::size_t i = 0; i < ranked.size() && static_cast<std::int64_t>(i) < count; ++i) {
            emit("top ", i + 1, ' ', ranked[i].name, ' ', money(ranked[i].account->balance), ranked[i].account->suffix());
        }
    }

    void set_rate(const Args &args) {
        arity(args, 2);
        const std::string &currency = parse_currency(args[0]);
        std::int64_t rate = parse_rate(args[1]);
        if (currency == kBase) throw CommandError("base currency");
        rates_[currency] = rate;
    }

    void report(const Args &args) {
        arity(args, 1);
        const std::string &currency = parse_currency(args[0]);
        known_currency(currency);
        emit("report ", currency, ' ', money(total_in(currency)));
    }

    std::map<std::string, Account> accounts_;
    // Ids only grow, so the map also lists holds in id order.
    std::map<std::int64_t, Hold> holds_;
    std::int64_t next_hold_ = 1;
    std::map<std::string, std::int64_t> rates_;
    std::vector<std::string> out_;
    std::unordered_map<std::string, std::function<void(int, const Args &)>> commands_;
};

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    Ledger ledger;
    std::string line;
    int number = 0;
    while (std::getline(std::cin, line)) ledger.run(++number, line);
    for (const auto &out : ledger.finish()) std::cout << out << '\n';
    return 0;
}
