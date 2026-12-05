#include <cstdint>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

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

// The sequence number of the entry with the key, or nothing if there is none.
static std::optional<std::int64_t> existing(ledger::Client &client, const std::string &key) {
    try {
        return client.@@lg_entry_by_key(«key»);
    } catch (const ledger::NotFound &) {
        return std::nullopt;
    }
}

// One post; nothing if the store says to retry.
static std::optional<std::int64_t> attempt(ledger::Client &client, std::int64_t draft, const std::string &key,
                                           std::int64_t date) {
    try {
        return client.@@lg_post(«draft, key, date»);
    } catch (const ledger::Retryable &) {
        return std::nullopt;
    }
}

struct Item {
    std::string fid, day, debit, credit;
    std::int64_t amount;
    std::string memo;
};

// The text after "ID: " and which count it adds to: 0 posted, 1 seen, 2 failed.
static std::pair<std::string, int> sync(ledger::Client &client, const Item &it) {
    std::string key = "feed:" + it.fid;
    if (auto seq = existing(client, key)) return {"seen " + std::to_string(*seq), 1};
    auto draft = client.@@lg_new_draft(«it.memo»);
    try {
        client.@@lg_draft_add(«draft, it.debit, it.amount»);
        client.@@lg_draft_add(«draft, it.credit, -it.amount»);
        std::string digits;
        for (char ch : it.day)
            if (ch != '-') digits += ch;
        for (int n = 1; n <= TRIES; n++)
            if (auto seq = attempt(client, draft, key, std::stoll(digits)))
                return {"posted " + std::to_string(*seq) + " tries " + std::to_string(n), 0};
    } catch (const ledger::Error &) {
        client.@@lg_draft_discard(«draft»);
        throw;
    }
    // A retryable failure may hide a commit, and only the key can tell.
    if (auto seq = existing(client, key)) return {"posted " + std::to_string(*seq) + " tries " + std::to_string(TRIES), 0};
    client.@@lg_draft_discard(«draft»);
    return {"gave up", 2};
}

static void run() {
    auto client = ledger::connect();
    std::ostringstream out;
    int counts[3] = {0, 0, 0};
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        Item it{};
        if (!(in >> it.fid >> it.day >> it.debit >> it.credit >> it.amount >> it.memo)) continue;
        std::pair<std::string, int> r;
        try {
            r = sync(client, it);
        } catch (const ledger::Error &e) {
            r = {kind(e), 2};
        }
        out << it.fid << ": " << r.first << "\n";
        counts[r.second]++;
    }
    out << "posted " << counts[0] << " seen " << counts[1] << " failed " << counts[2] << "\n";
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
