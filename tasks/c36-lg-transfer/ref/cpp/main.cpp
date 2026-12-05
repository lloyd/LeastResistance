#include <cctype>
#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ledger.hpp"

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
    auto dot = text.find('.');
    std::string whole = text.substr(0, dot);
    std::string frac = dot == std::string::npos ? "" : text.substr(dot + 1);
    auto nfrac = static_cast<std::int64_t>(frac.size());
    if (nfrac > scale) return std::nullopt;
    std::int64_t v = std::stoll(whole);
    for (std::int64_t i = 0; i < scale; i++) v = v * 10 + (i < nfrac ? frac[static_cast<std::size_t>(i)] - '0' : 0);
    return v;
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

// The sequence number of the entry with the key, or nothing if there is none.
static std::optional<std::int64_t> existing(ledger::Client &client, const std::string &key) {
    try {
        return client.@@lg_entry_by_key(«key»);
    } catch (const ledger::NotFound &) {
        return std::nullopt;
    }
}

class Desk {
  public:
    Desk() : client_(ledger::connect()) {}

    // The text after "KEY: " and which count it adds to: 0 posted, 1 failed, 2 skipped.
    std::pair<std::string, int> transfer(const std::string &key, const std::string &day, const std::string &src,
                                         const std::string &dst, const std::string &text) {
        if (auto seq = existing(client_, key)) return {"exists " + std::to_string(*seq), 2};
        std::string a = code_of(src), b = code_of(dst);
        auto amount = parse_amount(text, scales_[a]);
        if (!amount || *amount == 0) return {"bad amount", 1};
        std::int64_t got = *amount;
        std::vector<std::pair<std::string, std::int64_t>> lines{{src, -*amount}};
        if (a != b) {
            got = client_.@@lg_convert(«a, b, *amount»);
            if (got == 0) return {"too small", 1};
            lines.emplace_back(trading_account(a), *amount);
            lines.emplace_back(trading_account(b), -got);
        }
        lines.emplace_back(dst, got);
        auto draft = client_.@@lg_new_draft(«"transfer"»);
        std::int64_t seq = 0;
        try {
            for (const auto &[account, v] : lines) client_.@@lg_draft_add(«draft, account, v»);
            std::string digits;
            for (char ch : day)
                if (ch != '-') digits += ch;
            seq = client_.@@lg_post(«draft, key, std::stoll(digits)»);
        } catch (const ledger::Error &) {
            client_.@@lg_draft_discard(«draft»);
            throw;
        }
        return {"posted " + std::to_string(seq) + " " + money(*amount, scales_[a]) + " " + a + " -> " +
                    money(got, scales_[b]) + " " + b,
                0};
    }

  private:
    std::string code_of(const std::string &account) {
        auto it = currency_.find(account);
        if (it == currency_.end()) it = currency_.emplace(account, client_.@@lg_account_currency(«account»)).first;
        std::string code = it->second;
        if (scales_.find(code) == scales_.end()) scales_.emplace(code, client_.@@lg_currency_scale(«code»));
        return code;
    }

    std::string trading_account(const std::string &code) {
        std::string name = "fx_";
        for (char ch : code) name += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (trading_.count(name) == 0) {
            if (!client_.@@lg_account_exists(«name»)) client_.@@lg_open_account(«name, "equity", code»);
            trading_.insert(name);
        }
        return name;
    }

    ledger::Client client_;
    std::map<std::string, std::string> currency_;
    std::map<std::string, std::int64_t> scales_;
    std::set<std::string> trading_;
};

static void run() {
    Desk desk;
    std::ostringstream out;
    int counts[3] = {0, 0, 0};
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string key, day, src, dst, text;
        if (!(in >> key >> day >> src >> dst >> text)) continue;
        std::pair<std::string, int> r;
        try {
            r = desk.transfer(key, day, src, dst, text);
        } catch (const ledger::Error &e) {
            r = {kind(e), 1};
        }
        out << key << ": " << r.first << "\n";
        counts[r.second]++;
    }
    out << "posted " << counts[0] << " failed " << counts[1] << " skipped " << counts[2] << "\n";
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
