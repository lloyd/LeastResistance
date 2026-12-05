// parcelpost: a shipping service with a tracking state machine. See parcelpost.md.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace parcelpost {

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
struct BadAddress : Error {
    using Error::Error;
};
struct Unavailable : Error {
    using Error::Error;
};
struct Expired : Error {
    using Error::Error;
};
struct Insufficient : Error {
    using Error::Error;
};
struct Retryable : Error {
    using Error::Error;
};
struct Illegal : Error {
    using Error::Error;
};

namespace detail {

using Pair = std::pair<std::string, std::string>;

inline constexpr std::int64_t kMaxAmount = 1000000000;
inline constexpr std::int64_t kNoLimit = INT64_MAX;
inline const std::array<const char *, 8> kStatuses = {"created",   "labeled", "in_transit", "out_for_delivery",
                                                      "delivered", "held",    "lost",       "cancelled"};
inline const std::array<std::array<const char *, 3>, 7> kScans = {{
    {"accept", "labeled", "in_transit"},
    {"arrive", "in_transit", "in_transit"},
    {"depart", "in_transit", "in_transit"},
    {"out", "in_transit", "out_for_delivery"},
    {"miss", "out_for_delivery", "in_transit"},
    {"deliver", "out_for_delivery", "delivered"},
    {"lose", "in_transit", "lost"},
}};

struct Account {
    std::int64_t balance = 0;
    std::string status;
    std::vector<std::pair<std::int64_t, std::string>> ledger;
};

struct Address {
    std::string account, country, postal, city;
};

struct Parcel {
    std::string account, status;
    std::int64_t weight = 0;
    std::array<std::int64_t, 3> size{};
    std::int64_t from = 0, to = 0, origin = 0;
    std::string prev = "-", reason = "-";
    std::vector<Pair> events;
};

struct Label {
    std::int64_t parcel = 0;
    std::string carrier, service;
    std::int64_t price = 0;
    std::string status;
};

struct Pickup {
    std::string account;
    std::int64_t address = 0, day = 0;
    std::string status;
    std::vector<std::int64_t> members;
};

struct Quote {
    std::int64_t parcel = 0;
    std::string carrier, service;
    std::int64_t price = 0, made = 0, weight = 0;
};

inline bool is_name(const std::string &s, std::size_t max, bool extra) {
    return !s.empty() && s.size() <= max && std::all_of(s.begin(), s.end(), [extra](char c) {
               return (c >= 'a' && c <= 'z') || (extra && ((c >= '0' && c <= '9') || c == '_'));
           });
}

inline bool all_digits(const std::string &s, std::size_t from) {
    return std::all_of(s.begin() + static_cast<std::ptrdiff_t>(from), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

inline void check_name(const std::string &s) {
    if (!is_name(s, 16, true)) throw Invalid("bad name " + s);
}

inline void check_carrier(const std::string &s) {
    if (!is_name(s, 16, false)) throw Invalid("bad name " + s);
}

inline std::int64_t parse_id(const std::string &s, char letter) {
    if (s.size() < 2 || s.size() > 10 || s[0] != letter || s[1] == '0' || !all_digits(s, 1)) throw Invalid("bad identifier " + s);
    return std::stoll(s.substr(1));
}

inline void check_int(std::int64_t v, std::int64_t lo, std::int64_t hi) {
    if (v < lo || v > hi) throw Invalid("bad number " + std::to_string(v));
}

inline void check_status(const std::string &s) {
    if (!s.empty() && std::find(kStatuses.begin(), kStatuses.end(), s) == kStatuses.end()) throw Invalid("bad status " + s);
}

inline void check_size(std::int64_t weight, std::int64_t length, std::int64_t width, std::int64_t height) {
    check_int(weight, 1, 70000);
    for (auto side : {length, width, height}) check_int(side, 1, 200);
}

inline std::int64_t num(const std::string &s) {
    return s == "-" || s.empty() ? 0 : std::stoll(s.substr(1));
}

inline std::string ref(char letter, std::int64_t n) {
    return n ? std::string(1, letter) + std::to_string(n) : "-";
}

inline std::int64_t billable(const Parcel &p) {
    return std::max(p.weight, (p.size[0] * p.size[1] * p.size[2] + 4) / 5);
}

template <class T>
std::vector<T> page(const std::vector<T> &items, std::int64_t offset, std::int64_t limit) {
    std::vector<T> out;
    for (std::int64_t i = offset; i < static_cast<std::int64_t>(items.size()) && i - offset < limit; i++)
        out.push_back(items[static_cast<std::size_t>(i)]);
    return out;
}

template <class V>
V &lookup(std::map<std::int64_t, V> &m, std::int64_t n, const char *what) {
    auto it = m.find(n);
    if (it == m.end()) throw NotFound(std::string("no ") + what + " " + std::to_string(n));
    return it->second;
}

inline std::string upper(std::string s) {
    for (auto &c : s) c = static_cast<char>(c - 'a' + 'A');
    return s;
}

inline std::string padded(std::int64_t n) {
    std::string s = std::to_string(n);
    return s.size() < 6 ? std::string(6 - s.size(), '0') + s : s;
}

}  // namespace detail

class Client {
  private:
    std::string save_;
    std::int64_t calls_ = 0, ttl_ = 5, seq_ = 0, qseq_ = 0;
    std::map<std::string, std::pair<std::int64_t, std::int64_t>> countries_;
    std::map<std::string, bool> carriers_;
    std::map<std::tuple<std::string, std::string, std::int64_t>, std::pair<std::int64_t, std::int64_t>> rates_;
    std::set<std::tuple<std::string, std::string, std::int64_t>> fails_;
    std::map<std::pair<std::string, std::string>, std::int64_t> tries_;
    std::map<std::string, detail::Account> accounts_;
    std::map<std::int64_t, detail::Address> addresses_;
    std::map<std::int64_t, detail::Parcel> parcels_;
    std::map<std::int64_t, detail::Label> labels_;
    std::map<std::int64_t, detail::Pickup> pickups_;
    std::map<std::int64_t, detail::Quote> quotes_;

    std::string dump() const {
        std::ostringstream o;
        o << "ttl " << ttl_ << "\nseq " << seq_ << "\n";
        for (const auto &[cc, v] : countries_) o << "country " << cc << " " << v.first << " " << v.second << "\n";
        for (const auto &[n, up] : carriers_) o << "carrier " << n << (up ? " up" : " down") << "\n";
        for (const auto &[k, v] : rates_)
            o << "rate " << std::get<0>(k) << " " << std::get<1>(k) << " " << std::get<2>(k) << " " << v.first << " " << v.second << "\n";
        for (const auto &k : fails_) o << "fail " << std::get<0>(k) << " " << std::get<1>(k) << " " << std::get<2>(k) << "\n";
        for (const auto &[k, n] : tries_) o << "tries " << k.first << " " << k.second << " " << n << "\n";
        for (const auto &[name, a] : accounts_) {
            o << "account " << name << " " << a.balance << " " << a.status << "\n";
            for (const auto &[amount, memo] : a.ledger) o << "ledger " << amount << " " << memo << "\n";
        }
        for (const auto &[n, a] : addresses_)
            o << "address A" << n << " " << a.account << " " << a.country << " " << a.postal << " " << a.city << "\n";
        for (const auto &[n, p] : parcels_) {
            o << "parcel P" << n << " " << p.account << " " << p.status << " " << p.weight << " " << p.size[0] << " "
              << p.size[1] << " " << p.size[2] << " " << detail::ref('A', p.from) << " " << detail::ref('A', p.to) << " "
              << detail::ref('P', p.origin) << " " << p.prev << " " << p.reason << "\n";
            for (const auto &[code, place] : p.events) o << "event " << code << " " << place << "\n";
        }
        for (const auto &[n, l] : labels_)
            o << "label L" << n << " P" << l.parcel << " " << l.carrier << " " << l.service << " " << l.price << " " << l.status << "\n";
        for (const auto &[n, k] : pickups_) {
            o << "pickup K" << n << " " << k.account << " A" << k.address << " " << k.day << " " << k.status << "\n";
            for (auto m : k.members) o << "member P" << m << "\n";
        }
        return o.str();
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

    detail::Account &account_rec(const std::string &name) {
        auto it = accounts_.find(name);
        if (it == accounts_.end()) throw NotFound("no account " + name);
        return it->second;
    }

    detail::Account &open_account_rec(const std::string &name) {
        auto &a = account_rec(name);
        if (a.status == "closed") throw Denied("account " + name + " is closed");
        return a;
    }

    detail::Parcel &parcel_rec(const std::string &parcel) {
        return detail::lookup(parcels_, detail::parse_id(parcel, 'P'), "parcel");
    }

    detail::Label &label_rec(const std::string &label) {
        return detail::lookup(labels_, detail::parse_id(label, 'L'), "label");
    }

    detail::Pickup &pickup_rec(const std::string &pickup) {
        return detail::lookup(pickups_, detail::parse_id(pickup, 'K'), "pickup");
    }

    bool expired(const detail::Quote &q) const {
        return calls_ - q.made > ttl_ || detail::billable(parcels_.at(q.parcel)) != q.weight;
    }

    detail::Quote &quote_rec(const std::string &quote) {
        auto &q = detail::lookup(quotes_, detail::parse_id(quote, 'Q'), "quote");
        if (expired(q)) throw Expired("quote " + quote + " expired");
        return q;
    }

    std::int64_t zone(std::int64_t n) const {
        return countries_.at(addresses_.at(n).country).second;
    }

    std::int64_t validate(const std::string &country, const std::string &postal, const std::string &city) const {
        auto it = countries_.find(country);
        if (it == countries_.end()) throw BadAddress("unknown country " + country);
        if (static_cast<std::int64_t>(postal.size()) != it->second.first || !detail::all_digits(postal, 0))
            throw BadAddress("bad postal code " + postal);
        if (!detail::is_name(city, 20, false)) throw BadAddress("bad city " + city);
        return it->second.second;
    }

    void attempt(const std::string &op, const std::string &account) {
        auto n = ++tries_[{op, account}];
        if (fails_.count({op, account, n})) throw Retryable(op + " attempt " + std::to_string(n) + " for " + account + " failed");
    }

    std::int64_t open_pickup_of(std::int64_t parcel) const {
        for (const auto &[n, k] : pickups_)
            if (k.status == "open" && std::find(k.members.begin(), k.members.end(), parcel) != k.members.end()) return n;
        return 0;
    }

    std::int64_t new_id() {
        return ++seq_;
    }

    std::int64_t live_label_of(std::int64_t parcel) const {
        for (const auto &[n, l] : labels_)
            if (l.parcel == parcel && l.status == "active") return n;
        return 0;
    }

    std::vector<std::string> account_parcels(const std::string &account, const std::string &status) const {
        std::vector<std::string> out;
        for (const auto &[n, p] : parcels_)
            if (p.account == account && (status.empty() || p.status == status)) out.push_back("P" + std::to_string(n));
        return out;
    }

  public:
    Client(const std::string &text, std::string save) : save_(std::move(save)) {
        std::istringstream in(text);
        std::string line;
        std::string account;
        std::int64_t parcel = 0, pickup = 0;
        while (std::getline(in, line)) {
            std::istringstream ls(line);
            std::vector<std::string> f;
            for (std::string w; ls >> w;) f.push_back(w);
            if (f.empty()) continue;
            auto i = [&f](std::size_t k) { return std::stoll(f.at(k)); };
            const auto &op = f[0];
            if (op == "ttl") ttl_ = i(1);
            else if (op == "seq") seq_ = i(1);
            else if (op == "country") countries_[f.at(1)] = {i(2), i(3)};
            else if (op == "carrier") carriers_[f.at(1)] = f.at(2) == "up";
            else if (op == "rate") rates_[{f.at(1), f.at(2), i(3)}] = {i(4), i(5)};
            else if (op == "fail") fails_.insert({f.at(1), f.at(2), i(3)});
            else if (op == "tries") tries_[{f.at(1), f.at(2)}] = i(3);
            else if (op == "account") {
                account = f.at(1);
                accounts_[account] = {i(2), f.at(3), {}};
            } else if (op == "ledger") accounts_[account].ledger.emplace_back(i(1), f.at(2));
            else if (op == "address") addresses_[detail::num(f.at(1))] = {f.at(2), f.at(3), f.at(4), f.at(5)};
            else if (op == "parcel") {
                parcel = detail::num(f.at(1));
                detail::Parcel p;
                p.account = f.at(2);
                p.status = f.at(3);
                p.weight = i(4);
                p.size = {i(5), i(6), i(7)};
                p.from = detail::num(f.at(8));
                p.to = detail::num(f.at(9));
                p.origin = detail::num(f.at(10));
                p.prev = f.at(11);
                p.reason = f.at(12);
                parcels_[parcel] = p;
            } else if (op == "event") parcels_[parcel].events.emplace_back(f.at(1), f.at(2));
            else if (op == "label") labels_[detail::num(f.at(1))] = {detail::num(f.at(2)), f.at(3), f.at(4), i(5), f.at(6)};
            else if (op == "pickup") {
                pickup = detail::num(f.at(1));
                pickups_[pickup] = {f.at(2), detail::num(f.at(3)), i(4), f.at(5), {}};
            } else if (op == "member") pickups_[pickup].members.push_back(detail::num(f.at(1)));
        }
    }

    // Accounts

    // Creates an account.
    void @@pp_open_account(«const std::string &account») {
        run([&] {
            detail::check_name(account);
            if (accounts_.count(account)) throw Conflict("account " + account + " exists");
            accounts_[account] = {0, "open", {}};
            return 0;
        });
    }

    // Closes an account whose balance is 0.
    void @@pp_close_account(«const std::string &account») {
        run([&] {
            detail::check_name(account);
            auto &a = account_rec(account);
            if (a.status == "closed") throw Conflict("account " + account + " is closed");
            if (a.balance != 0) throw Conflict("account " + account + " has funds");
            a.status = "closed";
            return 0;
        });
    }

    // The account's balance.
    std::int64_t @@pp_balance(«const std::string &account») {
        return run([&] {
            detail::check_name(account);
            return account_rec(account).balance;
        });
    }

    // "open" or "closed".
    std::string @@pp_account_status(«const std::string &account») {
        return run([&] {
            detail::check_name(account);
            return account_rec(account).status;
        });
    }

    // Adds funds; returns the new balance.
    std::int64_t @@pp_deposit(«const std::string &account, std::int64_t amount») {
        return run([&] {
            detail::check_name(account);
            detail::check_int(amount, 1, detail::kMaxAmount);
            auto &a = open_account_rec(account);
            a.balance += amount;
            a.ledger.emplace_back(amount, "deposit");
            return a.balance;
        });
    }

    // Takes funds; returns the new balance.
    std::int64_t @@pp_withdraw(«const std::string &account, std::int64_t amount») {
        return run([&] {
            detail::check_name(account);
            detail::check_int(amount, 1, detail::kMaxAmount);
            auto &a = open_account_rec(account);
            if (a.balance < amount) throw Insufficient("account " + account + " has " + std::to_string(a.balance));
            a.balance -= amount;
            a.ledger.emplace_back(-amount, "withdraw");
            return a.balance;
        });
    }

    // Up to limit account names that sort after `after`, ascending.
    std::vector<std::string> @@pp_list_accounts(«const std::string &after, std::int64_t limit») {
        return run([&] {
            detail::check_int(limit, 1, 50);
            std::vector<std::string> out;
            for (const auto &kv : accounts_)
                if (kv.first > after && static_cast<std::int64_t>(out.size()) < limit) out.push_back(kv.first);
            return out;
        });
    }

    // Up to limit ledger entries from offset, as amount and memo pairs.
    std::vector<std::pair<std::int64_t, std::string>> @@pp_ledger(«const std::string &account, std::int64_t offset, std::int64_t limit») {
        return run([&] {
            detail::check_name(account);
            detail::check_int(offset, 0, detail::kNoLimit);
            detail::check_int(limit, 1, 50);
            return detail::page(account_rec(account).ledger, offset, limit);
        });
    }

    // The number of ledger entries.
    std::int64_t @@pp_ledger_size(«const std::string &account») {
        return run([&] {
            detail::check_name(account);
            return static_cast<std::int64_t>(account_rec(account).ledger.size());
        });
    }

    // Addresses

    // Validates and saves an address; returns its identifier.
    std::string @@pp_add_address(«const std::string &account, const std::string &country, const std::string &postal, const std::string &city») {
        return run([&] {
            detail::check_name(account);
            open_account_rec(account);
            validate(country, postal, city);
            auto n = new_id();
            addresses_[n] = {account, country, postal, city};
            return "A" + std::to_string(n);
        });
    }

    // Validates an address; returns its country's zone.
    std::int64_t @@pp_check_address(«const std::string &country, const std::string &postal, const std::string &city») {
        return run([&] { return validate(country, postal, city); });
    }

    // The zone of the address's country.
    std::int64_t @@pp_address_zone(«const std::string &address») {
        return run([&] {
            auto n = detail::parse_id(address, 'A');
            detail::lookup(addresses_, n, "address");
            return zone(n);
        });
    }

    // The account the address belongs to.
    std::string @@pp_address_owner(«const std::string &address») {
        return run([&] { return detail::lookup(addresses_, detail::parse_id(address, 'A'), "address").account; });
    }

    // Up to limit of the account's address identifiers from offset.
    std::vector<std::string> @@pp_list_addresses(«const std::string &account, std::int64_t offset, std::int64_t limit») {
        return run([&] {
            detail::check_name(account);
            detail::check_int(offset, 0, detail::kNoLimit);
            detail::check_int(limit, 1, 50);
            account_rec(account);
            std::vector<std::string> all;
            for (const auto &[n, a] : addresses_)
                if (a.account == account) all.push_back("A" + std::to_string(n));
            return detail::page(all, offset, limit);
        });
    }

    // Deletes an unused address.
    void @@pp_remove_address(«const std::string &address») {
        run([&] {
            auto n = detail::parse_id(address, 'A');
            detail::lookup(addresses_, n, "address");
            for (const auto &kv : parcels_)
                if (kv.second.status != "cancelled" && (kv.second.from == n || kv.second.to == n))
                    throw Conflict("address " + address + " is in use");
            for (const auto &kv : pickups_)
                if (kv.second.status == "open" && kv.second.address == n) throw Conflict("address " + address + " has a pickup");
            addresses_.erase(n);
            return 0;
        });
    }

    // Parcels

    // Creates a parcel; returns its identifier.
    std::string @@pp_create_parcel(«const std::string &account, std::int64_t weight, std::int64_t length, std::int64_t width, std::int64_t height») {
        return run([&] {
            detail::check_name(account);
            detail::check_size(weight, length, width, height);
            open_account_rec(account);
            auto n = new_id();
            detail::Parcel p;
            p.account = account;
            p.status = "created";
            p.weight = weight;
            p.size = {length, width, height};
            p.events.emplace_back("create", "-");
            parcels_[n] = p;
            return "P" + std::to_string(n);
        });
    }

    // Sets or replaces the parcel's route.
    void @@pp_set_route(«const std::string &parcel, const std::string &from, const std::string &to») {
        run([&] {
            auto n = detail::parse_id(parcel, 'P');
            auto a = detail::parse_id(from, 'A');
            auto b = detail::parse_id(to, 'A');
            auto &p = detail::lookup(parcels_, n, "parcel");
            const auto &src = detail::lookup(addresses_, a, "address");
            const auto &dst = detail::lookup(addresses_, b, "address");
            if (p.status != "created") throw Conflict("parcel " + parcel + " is " + p.status);
            if (src.account != p.account || dst.account != p.account) throw Denied("address of another account");
            if (a == b) throw BadAddress("route starts where it ends");
            p.from = a;
            p.to = b;
            return 0;
        });
    }

    // The parcel's status.
    std::string @@pp_parcel_status(«const std::string &parcel») {
        return run([&] { return parcel_rec(parcel).status; });
    }

    // The account the parcel belongs to.
    std::string @@pp_parcel_owner(«const std::string &parcel») {
        return run([&] { return parcel_rec(parcel).account; });
    }

    // The parcel's route, from and to.
    std::pair<std::string, std::string> @@pp_parcel_route(«const std::string &parcel») {
        return run([&] {
            const auto &p = parcel_rec(parcel);
            if (!p.from) throw Conflict("parcel " + parcel + " has no route");
            return std::make_pair("A" + std::to_string(p.from), "A" + std::to_string(p.to));
        });
    }

    // The parcel's weight.
    std::int64_t @@pp_parcel_weight(«const std::string &parcel») {
        return run([&] { return parcel_rec(parcel).weight; });
    }

    // The parcel's billable weight.
    std::int64_t @@pp_billable_weight(«const std::string &parcel») {
        return run([&] { return detail::billable(parcel_rec(parcel)); });
    }

    // Replaces the parcel's weight and sides.
    void @@pp_resize_parcel(«const std::string &parcel, std::int64_t weight, std::int64_t length, std::int64_t width, std::int64_t height») {
        run([&] {
            auto n = detail::parse_id(parcel, 'P');
            detail::check_size(weight, length, width, height);
            auto &p = detail::lookup(parcels_, n, "parcel");
            if (p.status != "created") throw Conflict("parcel " + parcel + " is " + p.status);
            p.weight = weight;
            p.size = {length, width, height};
            return 0;
        });
    }

    // Cancels a parcel that has no label.
    void @@pp_cancel_parcel(«const std::string &parcel») {
        run([&] {
            auto &p = parcel_rec(parcel);
            if (p.status != "created") throw Conflict("parcel " + parcel + " is " + p.status);
            p.status = "cancelled";
            p.events.emplace_back("cancel", "-");
            return 0;
        });
    }

    // Up to limit of the account's parcels with the status (empty: any), from offset.
    std::vector<std::string> @@pp_list_parcels(«const std::string &account, const std::string &status, std::int64_t offset, std::int64_t limit») {
        return run([&] {
            detail::check_name(account);
            detail::check_status(status);
            detail::check_int(offset, 0, detail::kNoLimit);
            detail::check_int(limit, 1, 50);
            account_rec(account);
            return detail::page(account_parcels(account, status), offset, limit);
        });
    }

    // How many of the account's parcels have the status (empty: any).
    std::int64_t @@pp_count_parcels(«const std::string &account, const std::string &status») {
        return run([&] {
            detail::check_name(account);
            detail::check_status(status);
            account_rec(account);
            return static_cast<std::int64_t>(account_parcels(account, status).size());
        });
    }

    // The parcel's active label.
    std::string @@pp_parcel_label(«const std::string &parcel») {
        return run([&] {
            parcel_rec(parcel);
            auto l = live_label_of(detail::parse_id(parcel, 'P'));
            if (!l) throw NotFound("parcel " + parcel + " has no label");
            return "L" + std::to_string(l);
        });
    }

    // The open pickup the parcel is on.
    std::string @@pp_parcel_pickup(«const std::string &parcel») {
        return run([&] {
            parcel_rec(parcel);
            auto k = open_pickup_of(detail::parse_id(parcel, 'P'));
            if (!k) throw NotFound("parcel " + parcel + " is on no pickup");
            return "K" + std::to_string(k);
        });
    }

    // Carriers and quotes

    // Every carrier's name, ascending.
    std::vector<std::string> @@pp_list_carriers() {
        return run([&] {
            std::vector<std::string> out;
            for (const auto &kv : carriers_) out.push_back(kv.first);
            return out;
        });
    }

    // Whether the carrier is up.
    bool @@pp_carrier_up(«const std::string &carrier») {
        return run([&] {
            detail::check_carrier(carrier);
            auto it = carriers_.find(carrier);
            if (it == carriers_.end()) throw NotFound("no carrier " + carrier);
            return it->second;
        });
    }

    // The carrier's services, ascending.
    std::vector<std::string> @@pp_list_services(«const std::string &carrier») {
        return run([&] {
            detail::check_carrier(carrier);
            if (!carriers_.count(carrier)) throw NotFound("no carrier " + carrier);
            std::set<std::string> seen;
            for (const auto &kv : rates_)
                if (std::get<0>(kv.first) == carrier) seen.insert(std::get<1>(kv.first));
            return std::vector<std::string>(seen.begin(), seen.end());
        });
    }

    // Makes a quote; returns its identifier.
    std::string @@pp_get_quote(«const std::string &parcel, const std::string &carrier, const std::string &service») {
        return run([&] {
            auto n = detail::parse_id(parcel, 'P');
            detail::check_carrier(carrier);
            detail::check_carrier(service);
            const auto &p = detail::lookup(parcels_, n, "parcel");
            auto it = carriers_.find(carrier);
            if (it == carriers_.end()) throw NotFound("no carrier " + carrier);
            if (p.status != "created") throw Conflict("parcel " + parcel + " is " + p.status);
            if (!p.from) throw Conflict("parcel " + parcel + " has no route");
            if (!it->second) throw Unavailable("carrier " + carrier + " is down");
            auto zone_diff = zone(p.from) - zone(p.to);
            std::int64_t z = 1 + (zone_diff < 0 ? -zone_diff : zone_diff);
            auto rate = rates_.find({carrier, service, z});
            if (rate == rates_.end()) throw NotFound("no " + carrier + " " + service + " rate for zone " + std::to_string(z));
            auto weight = detail::billable(p);
            quotes_[++qseq_] = {n, carrier, service, rate->second.first + rate->second.second * ((weight + 999) / 1000), calls_, weight};
            return "Q" + std::to_string(qseq_);
        });
    }

    // The quoted price.
    std::int64_t @@pp_quote_price(«const std::string &quote») {
        return run([&] { return quote_rec(quote).price; });
    }

    // How many more calls may use the quote after this one.
    std::int64_t @@pp_quote_left(«const std::string &quote») {
        return run([&] { return ttl_ - (calls_ - quote_rec(quote).made); });
    }

    // The quote's parcel.
    std::string @@pp_quote_parcel(«const std::string &quote») {
        return run([&] { return "P" + std::to_string(quote_rec(quote).parcel); });
    }

    // The quote's carrier and service.
    std::pair<std::string, std::string> @@pp_quote_service(«const std::string &quote») {
        return run([&] {
            const auto &q = quote_rec(quote);
            return std::make_pair(q.carrier, q.service);
        });
    }

    // The parcel's unexpired quotes, oldest first.
    std::vector<std::string> @@pp_list_quotes(«const std::string &parcel») {
        return run([&] {
            parcel_rec(parcel);
            auto n = detail::parse_id(parcel, 'P');
            std::vector<std::string> out;
            for (const auto &[k, q] : quotes_)
                if (q.parcel == n && !expired(q)) out.push_back("Q" + std::to_string(k));
            return out;
        });
    }

    // Labels

    // Buys a label with the quote; returns its identifier.
    std::string @@pp_buy_label(«const std::string &quote») {
        return run([&] {
            auto q = quote_rec(quote);
            auto &p = parcels_.at(q.parcel);
            if (p.status != "created") throw Conflict("parcel P" + std::to_string(q.parcel) + " is " + p.status);
            if (!carriers_.at(q.carrier)) throw Unavailable("carrier " + q.carrier + " is down");
            auto &a = accounts_.at(p.account);
            if (a.balance < q.price) throw Insufficient("account " + p.account + " has " + std::to_string(a.balance));
            attempt("label", p.account);
            auto n = new_id();
            labels_[n] = {q.parcel, q.carrier, q.service, q.price, "active"};
            a.balance -= q.price;
            a.ledger.emplace_back(-q.price, "L" + std::to_string(n));
            p.status = "labeled";
            p.events.emplace_back("label", "-");
            return "L" + std::to_string(n);
        });
    }

    // The price paid for the label.
    std::int64_t @@pp_label_price(«const std::string &label») {
        return run([&] { return label_rec(label).price; });
    }

    // The label's tracking number.
    std::string @@pp_label_tracking(«const std::string &label») {
        return run([&] { return detail::upper(label_rec(label).carrier) + detail::padded(detail::parse_id(label, 'L')); });
    }

    // The label's parcel.
    std::string @@pp_label_parcel(«const std::string &label») {
        return run([&] { return "P" + std::to_string(label_rec(label).parcel); });
    }

    // "active" or "void".
    std::string @@pp_label_status(«const std::string &label») {
        return run([&] { return label_rec(label).status; });
    }

    // The label's carrier and service.
    std::pair<std::string, std::string> @@pp_label_carrier(«const std::string &label») {
        return run([&] {
            const auto &l = label_rec(label);
            return std::make_pair(l.carrier, l.service);
        });
    }

    // Voids an unused label; returns the amount refunded.
    std::int64_t @@pp_void_label(«const std::string &label») {
        return run([&] {
            auto &l = label_rec(label);
            auto &p = parcels_.at(l.parcel);
            if (l.status == "void") throw Conflict("label " + label + " is void");
            if (p.status != "labeled") throw Conflict("parcel P" + std::to_string(l.parcel) + " is " + p.status);
            if (open_pickup_of(l.parcel)) throw Conflict("parcel P" + std::to_string(l.parcel) + " is on a pickup");
            attempt("void", p.account);
            auto &a = accounts_.at(p.account);
            a.balance += l.price;
            a.ledger.emplace_back(l.price, label);
            l.status = "void";
            p.status = "created";
            p.events.emplace_back("void", "-");
            return l.price;
        });
    }

    // The parcel whose active label has the tracking number.
    std::string @@pp_find_tracking(«const std::string &tracking») {
        return run([&] {
            std::size_t letters = 0;
            while (letters < tracking.size() && tracking[letters] >= 'A' && tracking[letters] <= 'Z') letters++;
            auto digits = tracking.substr(letters);
            if (letters < 1 || letters > 16 || digits.size() < 6 || digits.size() > 9 || !detail::all_digits(digits, 0))
                throw Invalid("bad tracking number " + tracking);
            auto n = std::stoll(digits);
            auto it = labels_.find(n);
            if (it == labels_.end() || it->second.status != "active" || detail::upper(it->second.carrier) != tracking.substr(0, letters) ||
                detail::padded(n) != digits)
                throw NotFound("no label with tracking number " + tracking);
            return "P" + std::to_string(it->second.parcel);
        });
    }

    // Every label of the parcel, oldest first.
    std::vector<std::string> @@pp_list_labels(«const std::string &parcel») {
        return run([&] {
            parcel_rec(parcel);
            auto n = detail::parse_id(parcel, 'P');
            std::vector<std::string> out;
            for (const auto &[k, l] : labels_)
                if (l.parcel == n) out.push_back("L" + std::to_string(k));
            return out;
        });
    }

    // Pickups

    // Creates an open pickup; returns its identifier.
    std::string @@pp_create_pickup(«const std::string &account, const std::string &address, std::int64_t day») {
        return run([&] {
            detail::check_name(account);
            auto n = detail::parse_id(address, 'A');
            detail::check_int(day, 1, 366);
            const auto &a = account_rec(account);
            const auto &addr = detail::lookup(addresses_, n, "address");
            if (a.status == "closed") throw Denied("account " + account + " is closed");
            if (addr.account != account) throw Denied("address " + address + " belongs to another account");
            for (const auto &kv : pickups_)
                if (kv.second.status == "open" && kv.second.address == n && kv.second.day == day)
                    throw Conflict("a pickup at " + address + " on day " + std::to_string(day) + " exists");
            auto k = new_id();
            pickups_[k] = {account, n, day, "open", {}};
            return "K" + std::to_string(k);
        });
    }

    // Adds the parcel to the pickup.
    void @@pp_pickup_add(«const std::string &pickup, const std::string &parcel») {
        run([&] {
            auto k = detail::parse_id(pickup, 'K');
            auto n = detail::parse_id(parcel, 'P');
            auto &pk = detail::lookup(pickups_, k, "pickup");
            const auto &p = detail::lookup(parcels_, n, "parcel");
            if (pk.status != "open") throw Conflict("pickup " + pickup + " is " + pk.status);
            if (p.account != pk.account) throw Denied("parcel " + parcel + " belongs to another account");
            if (p.status != "labeled") throw Conflict("parcel " + parcel + " is " + p.status);
            if (open_pickup_of(n)) throw Conflict("parcel " + parcel + " is on a pickup");
            if (p.from != pk.address) throw Conflict("parcel " + parcel + " does not start at the pickup");
            pk.members.push_back(n);
            return 0;
        });
    }

    // Takes the parcel off the pickup.
    void @@pp_pickup_remove(«const std::string &pickup, const std::string &parcel») {
        run([&] {
            auto k = detail::parse_id(pickup, 'K');
            auto n = detail::parse_id(parcel, 'P');
            auto &pk = detail::lookup(pickups_, k, "pickup");
            detail::lookup(parcels_, n, "parcel");
            if (pk.status != "open") throw Conflict("pickup " + pickup + " is " + pk.status);
            auto it = std::find(pk.members.begin(), pk.members.end(), n);
            if (it == pk.members.end()) throw Conflict("parcel " + parcel + " is not on pickup " + pickup);
            pk.members.erase(it);
            return 0;
        });
    }

    // The pickup's parcels in the order they were added.
    std::vector<std::string> @@pp_pickup_parcels(«const std::string &pickup») {
        return run([&] {
            std::vector<std::string> out;
            for (auto m : pickup_rec(pickup).members) out.push_back("P" + std::to_string(m));
            return out;
        });
    }

    // "open", "done" or "cancelled".
    std::string @@pp_pickup_status(«const std::string &pickup») {
        return run([&] { return pickup_rec(pickup).status; });
    }

    // Cancels an open pickup.
    void @@pp_cancel_pickup(«const std::string &pickup») {
        run([&] {
            auto &pk = pickup_rec(pickup);
            if (pk.status != "open") throw Conflict("pickup " + pickup + " is " + pk.status);
            pk.status = "cancelled";
            pk.members.clear();
            return 0;
        });
    }

    // Collects the pickup; returns how many parcels were accepted.
    std::int64_t @@pp_complete_pickup(«const std::string &pickup») {
        return run([&] {
            auto &pk = pickup_rec(pickup);
            if (pk.status != "open") throw Conflict("pickup " + pickup + " is " + pk.status);
            if (pk.members.empty()) throw Conflict("pickup " + pickup + " is empty");
            attempt("pickup", pk.account);
            std::int64_t accepted = 0;
            for (auto n : pk.members) {
                auto &p = parcels_.at(n);
                if (p.status == "labeled") {
                    p.status = "in_transit";
                    p.events.emplace_back("accept", "pickup");
                    accepted++;
                }
            }
            pk.status = "done";
            return accepted;
        });
    }

    // Up to limit of the account's pickups from offset.
    std::vector<std::string> @@pp_list_pickups(«const std::string &account, std::int64_t offset, std::int64_t limit») {
        return run([&] {
            detail::check_name(account);
            detail::check_int(offset, 0, detail::kNoLimit);
            detail::check_int(limit, 1, 50);
            account_rec(account);
            std::vector<std::string> all;
            for (const auto &[n, k] : pickups_)
                if (k.account == account) all.push_back("K" + std::to_string(n));
            return detail::page(all, offset, limit);
        });
    }

    // Tracking

    // Records a scan; returns the parcel's new status.
    std::string @@pp_scan(«const std::string &parcel, const std::string &event, const std::string &place») {
        return run([&] {
            auto n = detail::parse_id(parcel, 'P');
            if (std::none_of(detail::kScans.begin(), detail::kScans.end(), [&](const auto &s) { return event == s[0]; }))
                throw Invalid("bad event code " + event);
            detail::check_name(place);
            auto &p = detail::lookup(parcels_, n, "parcel");
            auto row = std::find_if(detail::kScans.begin(), detail::kScans.end(),
                                    [&](const auto &s) { return event == s[0] && p.status == s[1]; });
            if (row == detail::kScans.end()) throw Illegal("cannot " + event + " a parcel that is " + p.status);
            p.status = (*row)[2];
            p.events.emplace_back(event, place);
            return p.status;
        });
    }

    // Up to limit of the parcel's events numbered after `after`, as code and place pairs.
    std::vector<std::pair<std::string, std::string>> @@pp_history(«const std::string &parcel, std::int64_t after, std::int64_t limit») {
        return run([&] {
            auto n = detail::parse_id(parcel, 'P');
            detail::check_int(after, 0, detail::kNoLimit);
            detail::check_int(limit, 1, 20);
            return detail::page(detail::lookup(parcels_, n, "parcel").events, after, limit);
        });
    }

    // The number of events in the parcel's history.
    std::int64_t @@pp_event_count(«const std::string &parcel») {
        return run([&] { return static_cast<std::int64_t>(parcel_rec(parcel).events.size()); });
    }

    // Holds a parcel in transit or out for delivery.
    void @@pp_hold(«const std::string &parcel, const std::string &reason») {
        run([&] {
            auto n = detail::parse_id(parcel, 'P');
            detail::check_name(reason);
            auto &p = detail::lookup(parcels_, n, "parcel");
            if (p.status != "in_transit" && p.status != "out_for_delivery") throw Illegal("cannot hold a parcel that is " + p.status);
            p.prev = p.status;
            p.reason = reason;
            p.status = "held";
            p.events.emplace_back("hold", reason);
            return 0;
        });
    }

    // Releases a held parcel; returns its restored status.
    std::string @@pp_release(«const std::string &parcel») {
        return run([&] {
            auto &p = parcel_rec(parcel);
            if (p.status != "held") throw Illegal("cannot release a parcel that is " + p.status);
            p.status = p.prev;
            p.prev = "-";
            p.reason = "-";
            p.events.emplace_back("release", "-");
            return p.status;
        });
    }

    // Why a held parcel is held.
    std::string @@pp_hold_reason(«const std::string &parcel») {
        return run([&] {
            const auto &p = parcel_rec(parcel);
            if (p.status != "held") throw Conflict("parcel " + parcel + " is not held");
            return p.reason;
        });
    }

    // Creates a return for a delivered parcel; returns the new parcel's identifier.
    std::string @@pp_create_return(«const std::string &parcel») {
        return run([&] {
            auto n = detail::parse_id(parcel, 'P');
            auto &p = detail::lookup(parcels_, n, "parcel");
            if (p.status != "delivered") throw Conflict("parcel " + parcel + " is " + p.status);
            for (const auto &kv : parcels_)
                if (kv.second.origin == n && kv.second.status != "cancelled") throw Conflict("parcel " + parcel + " has a return");
            detail::Parcel r;
            r.account = p.account;
            r.status = "created";
            r.weight = p.weight;
            r.size = p.size;
            r.from = p.to;
            r.to = p.from;
            r.origin = n;
            r.events.emplace_back("create", "-");
            auto id = new_id();
            p.events.emplace_back("return", "P" + std::to_string(id));
            parcels_[id] = r;
            return "P" + std::to_string(id);
        });
    }

    // The parcel's latest return.
    std::string @@pp_return_of(«const std::string &parcel») {
        return run([&] {
            auto n = detail::parse_id(parcel, 'P');
            detail::lookup(parcels_, n, "parcel");
            for (auto it = parcels_.rbegin(); it != parcels_.rend(); ++it)
                if (it->second.origin == n) return "P" + std::to_string(it->first);
            throw NotFound("parcel " + parcel + " has no return");
        });
    }
};

// Loads the store. Not counted as a call.
inline Client connect() {
    std::ifstream in("parcelpost_fixture.txt");
    std::stringstream ss;
    ss << in.rdbuf();
    return Client(ss.str(), "parcelpost_state.txt");
}

}  // namespace parcelpost
