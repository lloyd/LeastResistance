#include <algorithm>
#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "gridline.hpp"
#include "ledger.hpp"
#include "parcelpost.hpp"
#include "quant.hpp"

constexpr int kTries = 3;

static std::string kind(const gridline::Error &e) {
    if (dynamic_cast<const gridline::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const gridline::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const gridline::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const gridline::OutOfBounds *>(&e)) return "out_of_bounds";
    if (dynamic_cast<const gridline::Busy *>(&e)) return "busy";
    if (dynamic_cast<const gridline::Locked *>(&e)) return "locked";
    if (dynamic_cast<const gridline::Unreachable *>(&e)) return "unreachable";
    return "full";
}

static std::string kind(const quant::Error &e) {
    if (dynamic_cast<const quant::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const quant::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const quant::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const quant::Denied *>(&e)) return "denied";
    if (dynamic_cast<const quant::Busy *>(&e)) return "busy";
    if (dynamic_cast<const quant::Mismatch *>(&e)) return "mismatch";
    if (dynamic_cast<const quant::Inexact *>(&e)) return "inexact";
    if (dynamic_cast<const quant::Insufficient *>(&e)) return "insufficient";
    if (dynamic_cast<const quant::Overflow *>(&e)) return "overflow";
    return "full";
}

static std::string kind(const parcelpost::Error &e) {
    if (dynamic_cast<const parcelpost::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const parcelpost::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const parcelpost::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const parcelpost::Denied *>(&e)) return "denied";
    if (dynamic_cast<const parcelpost::BadAddress *>(&e)) return "bad_address";
    if (dynamic_cast<const parcelpost::Unavailable *>(&e)) return "unavailable";
    if (dynamic_cast<const parcelpost::Expired *>(&e)) return "expired";
    if (dynamic_cast<const parcelpost::Insufficient *>(&e)) return "insufficient";
    if (dynamic_cast<const parcelpost::Retryable *>(&e)) return "retryable";
    return "illegal";
}

static std::string kind(const ledger::Error &e) {
    if (dynamic_cast<const ledger::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const ledger::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const ledger::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const ledger::Unbalanced *>(&e)) return "unbalanced";
    if (dynamic_cast<const ledger::Closed *>(&e)) return "closed";
    return "retryable";
}

struct Bin {
    std::int64_t x, y, stock;
};

// The SKU's unit mass and unit cost, or the kind of the failure that loading them met.
using Item = std::variant<std::pair<quant::Quantity, quant::Quantity>, std::string>;
using Taken = std::vector<std::pair<Bin *, std::int64_t>>;

class Depot {
  public:
    explicit Depot(std::map<std::string, std::vector<std::string>> &cfg)
        : account_(cfg["account"][0]), dock_(cfg["dock"][0]), map_(cfg["map"][0]), value_(cfg["value"][0]),
          date_(std::stoll(cfg["date"][0])) {}

    // Reads the map once: the bins of every SKU, in row-major order, leaving
    // out locked cells.
    void setup() {
        const gridline::Rect area = grid_.@@gl_extent(«map_»);
        const auto skus = grid_.@@gl_read_rect(«map_, "sku", area»);
        const auto stock = grid_.@@gl_read_rect(«map_, "stock", area»);
        const auto locks = grid_.@@gl_locks(«map_»);
        for (std::int64_t y = 0; y < area.h; y++) {
            for (std::int64_t x = 0; x < area.w; x++) {
                const auto i = static_cast<std::size_t>(y * area.w + x);
                const bool locked = std::any_of(locks.begin(), locks.end(), [&](const auto &l) {
                    const gridline::Rect &r = l.second;
                    return r.x <= x && x < r.x + r.w && r.y <= y && y < r.y + r.h;
                });
                if (skus[i] != 0 && !locked) bins_[skus[i]].push_back(Bin{x, y, stock[i]});
            }
        }
    }

    std::string order(const std::vector<std::string> &f) {
        const std::string &oid = f[0], &dst = f[3], &carrier = f[7], &service = f[8];
        const std::int64_t sku = std::stoll(f[1]), qty = std::stoll(f[2]);
        const std::int64_t length = std::stoll(f[4]), width = std::stoll(f[5]), height = std::stoll(f[6]);
        const std::string key = "ord:" + oid;
        if (auto done = booked(key)) return *done;
        const Item &it = item(sku);
        if (const auto *why = std::get_if<std::string>(&it)) return *why;
        const auto &[mass, unit_cost] = std::get<0>(it);
        std::int64_t weight = 0, cost = 0;
        try {
            const quant::Quantity total_mass = units_.@@qu_scale(«mass, qty, 1, "exact"»);
            weight = units_.@@qu_convert(«total_mass, "g", "ceil"»).amount;
            const quant::Quantity total_cost = units_.@@qu_scale(«unit_cost, qty, 1, "exact"»);
            cost = units_.@@qu_convert(«total_cost, "ct", "exact"»).amount;
        } catch (const quant::Error &e) {
            return kind(e);
        }
        Taken taken;
        if (auto why = take(sku, qty, taken)) return *why;
        std::string parcel;
        try {
            parcel = post_.@@pp_create_parcel(«account_, weight, length, width, height»);
        } catch (const parcelpost::Error &e) {
            put_back(taken);
            return kind(e);
        }
        std::string label;
        try {
            post_.@@pp_set_route(«parcel, dock_, dst»);
            label = buy(parcel, carrier, service);
        } catch (const parcelpost::Error &e) {
            post_.@@pp_cancel_parcel(«parcel»);
            put_back(taken);
            return kind(e);
        }
        const std::int64_t price = post_.@@pp_label_price(«label»);
        std::string why;
        try {
            withdraw(cost);
            std::string failed;
            if (const auto seq = book(key, carrier, cost, price, failed)) {
                shipped_++;
                cost_ += cost;
                postage_ += price;
                return "shipped " + parcel + " " + label + " weight " + std::to_string(weight) + " cost " +
                       std::to_string(cost) + " price " + std::to_string(price) + " as " + std::to_string(*seq);
            }
            refund(cost);
            why = "voided " + failed;
        } catch (const quant::Error &e) {
            why = "unvalued " + kind(e);
        }
        void_label(label);
        post_.@@pp_cancel_parcel(«parcel»);
        put_back(taken);
        return why;
    }

    std::string summary() {
        std::string value;
        try {
            const quant::Quantity held = units_.@@qu_load(«value_»);
            value = units_.@@qu_format(«held»);
        } catch (const quant::Error &e) {
            value = kind(e);
        }
        return "shipped " + std::to_string(shipped_) + " cost " + std::to_string(cost_) + " postage " +
               std::to_string(postage_) + " value " + value;
    }

  private:
    // What to print when the key settles the order, or nothing when it is new.
    std::optional<std::string> booked(const std::string &key) {
        try {
            return "booked " + std::to_string(books_.@@lg_entry_by_key(«key»));
        } catch (const ledger::NotFound &) {
            return std::nullopt;
        } catch (const ledger::Error &e) {
            return kind(e);
        }
    }

    // The SKU's unit mass and unit cost, loaded once per run.
    const Item &item(std::int64_t sku) {
        auto found = items_.find(sku);
        if (found != items_.end()) return found->second;
        Item it;
        try {
            const quant::Quantity mass = units_.@@qu_load(«"mass_" + std::to_string(sku)»);
            it = std::make_pair(mass, units_.@@qu_load(«"cost_" + std::to_string(sku)»));
        } catch (const quant::Error &e) {
            it = kind(e);
        }
        return items_.emplace(sku, std::move(it)).first->second;
    }

    // Shifts a bin's stock, trying again while busy, up to tries attempts (0
    // for no limit).
    void shift(Bin &b, std::int64_t delta, int tries) {
        for (int n = 1;; n++) {
            try {
                grid_.@@gl_shift(«map_, "stock", gridline::Rect{b.x, b.y, 1, 1}, delta»);
                b.stock += delta;
                return;
            } catch (const gridline::Busy &) {
                if (n == tries) throw;
            }
        }
    }

    void put_back(const Taken &taken) {
        for (const auto &[b, n] : taken) shift(*b, n, 0);
    }

    // Takes qty units from the SKU's bins into taken; what to print when it cannot.
    std::optional<std::string> take(std::int64_t sku, std::int64_t qty, Taken &taken) {
        Taken plan;
        std::int64_t left = qty;
        for (Bin &b : bins_[sku]) {
            if (left == 0) break;
            if (b.stock > 0) {
                const std::int64_t n = std::min(b.stock, left);
                plan.emplace_back(&b, n);
                left -= n;
            }
        }
        if (left > 0) return "short";
        for (const auto &[b, n] : plan) {
            try {
                shift(*b, -n, kTries);
            } catch (const gridline::Error &e) {
                put_back(taken);
                taken.clear();
                return kind(e);
            }
            taken.emplace_back(b, n);
        }
        return std::nullopt;
    }

    // Buys a label for the parcel, or throws the failure that ends trying.
    std::string buy(const std::string &parcel, const std::string &carrier, const std::string &service) {
        std::string quote = post_.@@pp_get_quote(«parcel, carrier, service»);
        int failed = 0;
        for (;;) {
            try {
                return post_.@@pp_buy_label(«quote»);
            } catch (const parcelpost::Retryable &) {
                if (++failed == kTries) throw;
            } catch (const parcelpost::Expired &) {
                quote = post_.@@pp_get_quote(«parcel, carrier, service»);
            }
        }
    }

    void void_label(const std::string &label) {
        for (;;) {
            try {
                post_.@@pp_void_label(«label»);
                return;
            } catch (const parcelpost::Retryable &) {
                continue;
            }
        }
    }

    void withdraw(std::int64_t amount) {
        const quant::Quantity q(amount, "ct");
        for (int n = 1;; n++) {
            try {
                units_.@@qu_withdraw(«value_, q»);
                return;
            } catch (const quant::Busy &) {
                if (n == kTries) throw;
            }
        }
    }

    void refund(std::int64_t amount) {
        const quant::Quantity q(amount, "ct");
        for (;;) {
            try {
                units_.@@qu_deposit(«value_, q»);
                return;
            } catch (const quant::Busy &) {
                continue;
            }
        }
    }

    // Posts the draft: the entry's sequence number, or nothing if no post committed.
    std::optional<std::int64_t> post(std::int64_t draft, const std::string &key) {
        for (int n = 0; n < kTries; n++) {
            try {
                return books_.@@lg_post(«draft, key, date_»);
            } catch (const ledger::Retryable &) {
                continue;
            }
        }
        // A retryable failure may hide a commit, and only the key can tell.
        try {
            return books_.@@lg_entry_by_key(«key»);
        } catch (const ledger::NotFound &) {
            return std::nullopt;
        }
    }

    // The entry's sequence number, or nothing with the kind of the failure in why.
    std::optional<std::int64_t> book(const std::string &key, const std::string &carrier, std::int64_t cost,
                                     std::int64_t price, std::string &why) {
        const std::int64_t draft = books_.@@lg_new_draft(«"ord"»);
        const std::vector<std::pair<std::string, std::int64_t>> lines = {
            {"cogs", cost}, {"inventory", -cost}, {"shipping:" + carrier, price}, {"postage", -price}};
        std::optional<std::int64_t> seq;
        why = "retryable";
        try {
            for (const auto &[account, amount] : lines) books_.@@lg_draft_add(«draft, account, amount»);
            seq = post(draft, key);
        } catch (const ledger::Error &e) {
            why = kind(e);
        }
        if (!seq) books_.@@lg_draft_discard(«draft»);
        return seq;
    }

    gridline::Client grid_ = gridline::connect();
    quant::Client units_ = quant::connect();
    parcelpost::Client post_ = parcelpost::connect();
    ledger::Client books_ = ledger::connect();
    std::string account_, dock_, map_, value_;
    std::int64_t date_;
    std::map<std::int64_t, std::vector<Bin>> bins_;
    std::map<std::int64_t, Item> items_;
    std::int64_t shipped_ = 0, cost_ = 0, postage_ = 0;
};

static void run() {
    std::map<std::string, std::vector<std::string>> cfg;
    std::vector<std::vector<std::string>> orders;
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (f.empty()) continue;
        std::vector<std::string> rest(f.begin() + 1, f.end());
        if (f[0] == "order")
            orders.push_back(rest);
        else
            cfg[f[0]] = rest;
    }
    Depot d(cfg);
    try {
        d.setup();
    } catch (const gridline::Error &e) {
        std::cout << "map: " << kind(e) << "\n";
        return;
    }
    std::ostringstream out;
    for (const auto &f : orders) out << f[0] << ": " << d.order(f) << "\n";
    out << d.summary() << "\n";
    std::cout << out.str();
}

int main() {
    try {
        run();
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
