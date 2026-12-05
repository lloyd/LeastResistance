#include <cstdint>
#include <functional>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ledger.hpp"

constexpr int TRIES = 3;

static std::string kind(const ledger::Error &e) {
    if (dynamic_cast<const ledger::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const ledger::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const ledger::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const ledger::Unbalanced *>(&e)) return "unbalanced";
    if (dynamic_cast<const ledger::Closed *>(&e)) return "closed";
    return "retryable";
}

struct Block {
    std::int64_t seq = 0, date = 0;
    std::string key;
    std::vector<std::pair<std::string, std::int64_t>> lines;
};

class Fixer {
  public:
    Fixer() : c_(ledger::connect()) {}

    // The text after "KEY: " and which count it adds to: 0 fixed, 1 failed, 2 already.
    std::pair<std::string, int> fix(const Block &b) {
        if (auto done = lookup(b.key)) return {"already " + std::to_string(*done), 2};
        auto memo = c_.@@lg_entry_memo(«b.seq»);
        auto draft = c_.@@lg_new_draft(«memo»);
        std::string rev_key = b.key + ":rev";
        std::optional<std::int64_t> rev;
        try {
            for (const auto &[account, v] : b.lines) c_.@@lg_draft_add(«draft, account, v»);
            rev = retried([&] { return c_.@@lg_reverse(«b.seq, rev_key, b.date»); }, rev_key);
        } catch (const ledger::Error &) {
            c_.@@lg_draft_discard(«draft»);
            throw;
        }
        if (!rev) {
            c_.@@lg_draft_discard(«draft»);
            return {"gave up", 1};
        }
        std::string why = "retryable";
        std::optional<std::int64_t> made;
        try {
            made = retried([&] { return c_.@@lg_post(«draft, b.key, b.date»); }, b.key);
        } catch (const ledger::Error &e) {
            why = kind(e);
        }
        if (made)
            return {"reversed " + std::to_string(b.seq) + " as " + std::to_string(*rev) + " posted " +
                        std::to_string(*made),
                    0};
        c_.@@lg_draft_discard(«draft»);
        std::string undo_key = b.key + ":undo";
        std::optional<std::int64_t> undo;
        try {
            undo = retried([&] { return c_.@@lg_reverse(«*rev, undo_key, b.date»); }, undo_key);
        } catch (const ledger::Error &) {
            undo.reset();
        }
        return {(undo ? "rolled back " : "rollback failed ") + why, 1};
    }

  private:
    std::optional<std::int64_t> lookup(const std::string &key) {
        try {
            return c_.@@lg_entry_by_key(«key»);
        } catch (const ledger::NotFound &) {
            return std::nullopt;
        }
    }

    // The call's result, retried while the store says to; after the last try
    // the key tells whether one committed. Nothing if none did.
    std::optional<std::int64_t> retried(const std::function<std::int64_t()> &call, const std::string &key) {
        for (int i = 0; i < TRIES; i++) {
            try {
                return call();
            } catch (const ledger::Retryable &) {
                continue;
            }
        }
        return lookup(key);
    }

    ledger::Client c_;
};

static void run() {
    std::vector<Block> blocks;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string a, b, c, d;
        if (!(in >> a) || a == "end") continue;
        in >> b >> c >> d;
        if (a == "fix") {
            Block k;
            k.seq = std::stoll(b);
            k.key = c;
            std::string digits;
            for (char ch : d)
                if (ch != '-') digits += ch;
            k.date = std::stoll(digits);
            blocks.push_back(k);
        } else if (!blocks.empty()) {
            blocks.back().lines.emplace_back(a, std::stoll(b));
        }
    }
    Fixer fixer;
    std::ostringstream out;
    int counts[3] = {0, 0, 0};
    for (const auto &b : blocks) {
        std::pair<std::string, int> r;
        try {
            r = fixer.fix(b);
        } catch (const ledger::Error &e) {
            r = {kind(e), 1};
        }
        out << b.key << ": " << r.first << "\n";
        counts[r.second]++;
    }
    out << "fixed " << counts[0] << " failed " << counts[1] << " already " << counts[2] << "\n";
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
