#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ledger.hpp"

struct Txn {
    std::string key, day, memo;
    std::vector<std::pair<std::string, std::string>> lines;
};

struct BadAmount {};

static std::string kind(const ledger::Error &e) {
    if (dynamic_cast<const ledger::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const ledger::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const ledger::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const ledger::Unbalanced *>(&e)) return "unbalanced";
    if (dynamic_cast<const ledger::Closed *>(&e)) return "closed";
    return "retryable";
}

// Minor units, or nothing if the amount has more decimals than the scale.
static std::optional<std::int64_t> parse_amount(const std::string &text, std::int64_t scale) {
    bool neg = !text.empty() && text[0] == '-';
    std::string body = neg ? text.substr(1) : text;
    auto dot = body.find('.');
    std::string whole = body.substr(0, dot);
    std::string frac = dot == std::string::npos ? "" : body.substr(dot + 1);
    if (static_cast<std::int64_t>(frac.size()) > scale) return std::nullopt;
    std::int64_t v = std::stoll(whole);
    for (std::int64_t i = 0; i < scale; i++) v = v * 10 + (i < static_cast<std::int64_t>(frac.size()) ? frac[static_cast<std::size_t>(i)] - '0' : 0);
    return neg ? -v : v;
}

class Batch {
  public:
    Batch() : client_(ledger::connect()) {}
    ledger::Client &client() { return client_; }

    std::vector<std::int64_t> amounts(const Txn &t) {
        std::vector<std::int64_t> out;
        for (const auto &[account, text] : t.lines) {
            auto it = currency_.find(account);
            if (it == currency_.end()) it = currency_.emplace(account, client_.@@lg_account_currency(«account»)).first;
            const std::string &code = it->second;
            auto sc = scales_.find(code);
            if (sc == scales_.end()) sc = scales_.emplace(code, client_.@@lg_currency_scale(«code»)).first;
            auto v = parse_amount(text, sc->second);
            if (!v) throw BadAmount{};
            out.push_back(*v);
        }
        return out;
    }

    std::int64_t post(const Txn &t) {
        auto vals = amounts(t);
        auto draft = client_.@@lg_new_draft(«t.memo»);
        try {
            for (std::size_t i = 0; i < t.lines.size(); i++) client_.@@lg_draft_add(«draft, t.lines[i].first, vals[i]»);
            std::string digits;
            for (char ch : t.day)
                if (ch != '-') digits += ch;
            return client_.@@lg_post(«draft, t.key, std::stoll(digits)»);
        } catch (const ledger::Error &) {
            client_.@@lg_draft_discard(«draft»);
            throw;
        }
    }

  private:
    ledger::Client client_;
    std::map<std::string, std::string> currency_;
    std::map<std::string, std::int64_t> scales_;
};

// The sequence number of the entry with the key, or nothing if there is none.
static std::optional<std::int64_t> existing(ledger::Client &client, const std::string &key) {
    try {
        return client.@@lg_entry_by_key(«key»);
    } catch (const ledger::NotFound &) {
        return std::nullopt;
    }
}

static void run() {
    std::vector<Txn> batch;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string a, b, c, d;
        if (!(in >> a)) continue;
        in >> b >> c >> d;
        if (a == "txn") batch.push_back({b, c, d, {}});
        else if (a != "end") batch.back().lines.emplace_back(a, b);
    }
    Batch b;
    std::ostringstream out;
    int posted = 0, failed = 0, skipped = 0;
    for (const auto &t : batch) {
        try {
            if (auto seq = existing(b.client(), t.key)) {
                out << t.key << ": exists " << *seq << "\n";
                skipped++;
                continue;
            }
        } catch (const ledger::Error &e) {
            out << t.key << ": " << kind(e) << "\n";
            failed++;
            continue;
        }
        try {
            auto seq = b.post(t);
            out << t.key << ": posted " << seq << "\n";
            posted++;
        } catch (const ledger::Error &e) {
            out << t.key << ": " << kind(e) << "\n";
            failed++;
        } catch (const BadAmount &) {
            out << t.key << ": bad amount\n";
            failed++;
        }
    }
    out << "posted " << posted << " failed " << failed << " skipped " << skipped << "\n";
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
