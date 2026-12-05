#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

#include "ledger.hpp"

static const std::string RETAINED = "equity:retained";

static std::string kind(const ledger::Error &e) {
    if (dynamic_cast<const ledger::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const ledger::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const ledger::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const ledger::Unbalanced *>(&e)) return "unbalanced";
    if (dynamic_cast<const ledger::Closed *>(&e)) return "closed";
    return "retryable";
}

static std::string money(std::int64_t v, std::int64_t scale) {
    if (scale == 0) return std::to_string(v);
    std::int64_t unit = 1;
    for (std::int64_t i = 0; i < scale; i++) unit *= 10;
    std::int64_t a = v < 0 ? -v : v;
    std::string frac = std::to_string(a % unit);
    frac.insert(0, static_cast<std::size_t>(scale) - frac.size(), '0');
    return (v < 0 ? "-" : "") + std::to_string(a / unit) + "." + frac;
}

static std::int64_t last_day(std::int64_t period) {
    std::int64_t y = period / 100, m = period % 100;
    if (m == 2) return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0) ? 29 : 28;
    return m == 4 || m == 6 || m == 9 || m == 11 ? 30 : 31;
}

// The sequence number of the entry with the key, or nothing if there is none.
static std::optional<std::int64_t> existing(ledger::Client &client, const std::string &key) {
    try {
        return client.@@lg_entry_by_key(«key»);
    } catch (const ledger::NotFound &) {
        return std::nullopt;
    }
}

class Closer {
  public:
    Closer(ledger::Client &client, std::string code, std::int64_t scale)
        : client_(client), code_(std::move(code)), scale_(scale) {}

    std::string close(std::int64_t period) {
        if (client_.@@lg_period_closed(«period»)) return "already closed";
        std::string key = "close:" + std::to_string(period);
        std::string msg;
        if (auto seq = existing(client_, key)) msg = "entry " + std::to_string(*seq) + " exists";
        else msg = post(period, key);
        client_.@@lg_close_period(«period»);
        return msg;
    }

  private:
    // Whether the account's lines go into the closing entry.
    bool counts(const std::string &account) {
        auto t = types_.find(account);
        if (t == types_.end()) t = types_.emplace(account, client_.@@lg_account_type(«account»)).first;
        if (t->second != "income" && t->second != "expense") return false;
        auto c = currency_.find(account);
        if (c == currency_.end()) c = currency_.emplace(account, client_.@@lg_account_currency(«account»)).first;
        return c->second == code_;
    }

    std::map<std::string, std::int64_t> sums(std::int64_t period) {
        std::map<std::string, std::int64_t> net;
        for (std::int64_t after = 0;;) {
            auto page = client_.@@lg_entries_dated(«period * 100 + 1, period * 100 + 31, after, 100»);
            for (auto seq : page)
                for (const auto &[account, v] : client_.@@lg_entry_lines(«seq»))
                    if (counts(account)) net[account] += v;
            if (page.size() < 100) break;
            after = page.back();
        }
        for (auto it = net.begin(); it != net.end();) it = it->second == 0 ? net.erase(it) : std::next(it);
        return net;
    }

    std::string post(std::int64_t period, const std::string &key) {
        auto net = sums(period);
        if (net.empty()) return "no entry";
        std::int64_t total = 0;
        for (const auto &[account, v] : net) total += v;
        auto draft = client_.@@lg_new_draft(«"closing"»);
        std::int64_t seq = 0;
        try {
            for (const auto &[account, v] : net) client_.@@lg_draft_add(«draft, account, -v»);
            if (total != 0) client_.@@lg_draft_add(«draft, RETAINED, total»);
            seq = client_.@@lg_post(«draft, key, period * 100 + last_day(period)»);
        } catch (const ledger::Error &) {
            client_.@@lg_draft_discard(«draft»);
            throw;
        }
        return "entry " + std::to_string(seq) + " profit " + money(-total, scale_) + " " + code_;
    }

    ledger::Client &client_;
    std::string code_;
    std::int64_t scale_;
    std::map<std::string, std::string> types_, currency_;
};

static void run() {
    auto client = ledger::connect();
    std::ostringstream out;
    std::string code;
    std::int64_t scale = 0;
    try {
        code = client.@@lg_account_currency(«RETAINED»);
        scale = client.@@lg_currency_scale(«code»);
    } catch (const ledger::Error &e) {
        std::cout << RETAINED << ": " << kind(e) << "\n";
        return;
    }
    Closer closer(client, code, scale);
    for (std::string text; std::cin >> text;) {
        std::string msg;
        try {
            msg = closer.close(std::stoll(text));
        } catch (const ledger::Error &e) {
            msg = kind(e);
        }
        out << text << ": " << msg << "\n";
    }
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
