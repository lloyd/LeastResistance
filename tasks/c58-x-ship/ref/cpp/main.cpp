#include <array>
#include <cstdint>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "ledger.hpp"
#include "parcelpost.hpp"

constexpr int kTries = 3;
const std::string kPostage = "postage";

static std::string kind(const ledger::Error &e) {
    if (dynamic_cast<const ledger::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const ledger::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const ledger::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const ledger::Unbalanced *>(&e)) return "unbalanced";
    if (dynamic_cast<const ledger::Closed *>(&e)) return "closed";
    return "retryable";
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

class Shipper {
  public:
    Shipper(std::string account, std::int64_t date) : account_(std::move(account)), date_(date) {}

    std::string order(const std::vector<std::string> &f) {
        const std::string &oid = f[1], &src = f[2], &dst = f[3], &carrier = f[8], &service = f[9];
        std::array<std::int64_t, 4> dims{};
        for (std::size_t i = 0; i < dims.size(); i++) dims[i] = std::stoll(f[4 + i]);
        const std::string key = "ship:" + oid;
        if (auto why = booked(key)) return *why;
        std::string parcel;
        try {
            parcel = post_.@@pp_create_parcel(«account_, dims[0], dims[1], dims[2], dims[3]»);
        } catch (const parcelpost::Error &e) {
            return kind(e);
        }
        std::string label;
        try {
            post_.@@pp_set_route(«parcel, src, dst»);
            label = buy(parcel, carrier, service);
        } catch (const parcelpost::Error &e) {
            post_.@@pp_cancel_parcel(«parcel»);
            return kind(e);
        }
        const std::int64_t price = post_.@@pp_label_price(«label»);
        const std::int64_t draft = books_.@@lg_new_draft(«"ship"»);
        std::optional<std::int64_t> seq;
        std::string why = "retryable";
        try {
            books_.@@lg_draft_add(«draft, "shipping:" + carrier, price»);
            books_.@@lg_draft_add(«draft, kPostage, -price»);
            seq = charge(draft, key);
        } catch (const ledger::Error &e) {
            why = kind(e);
        }
        if (!seq) {
            books_.@@lg_draft_discard(«draft»);
            void_label(label);
            post_.@@pp_cancel_parcel(«parcel»);
            return "voided " + why;
        }
        shipped_++;
        cost_ += price;
        return "shipped " + parcel + " " + label + " " + std::to_string(price) + " as " + std::to_string(*seq);
    }

    std::string summary() {
        std::string balance;
        try {
            balance = std::to_string(post_.@@pp_balance(«account_»));
        } catch (const parcelpost::Error &e) {
            balance = kind(e);
        }
        return "shipped " + std::to_string(shipped_) + " cost " + std::to_string(cost_) + " balance " + balance;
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

    // The entry's sequence number, or nothing if no post committed.
    std::optional<std::int64_t> charge(std::int64_t draft, const std::string &key) {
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

    parcelpost::Client post_ = parcelpost::connect();
    ledger::Client books_ = ledger::connect();
    std::string account_;
    std::int64_t date_;
    std::int64_t shipped_ = 0, cost_ = 0;
};

static void run() {
    std::vector<std::vector<std::string>> lines;
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (!f.empty()) lines.push_back(f);
    }
    Shipper s(lines[0][1], std::stoll(lines[1][1]));
    std::ostringstream out;
    for (std::size_t i = 2; i < lines.size(); i++) out << lines[i][1] << ": " << s.order(lines[i]) << "\n";
    out << s.summary() << "\n";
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
