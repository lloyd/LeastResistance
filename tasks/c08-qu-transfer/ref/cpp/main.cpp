#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

#include "quant.hpp"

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
    if (dynamic_cast<const quant::Full *>(&e)) return "full";
    throw std::bad_cast();
}

struct Step {
    bool withdrew;
    std::string reg;
    quant::Quantity q;
};

// Runs one batch; on failure rolls it back and returns the move number and the failure's kind.
static std::optional<std::pair<int, std::string>> run_batch(quant::Client &client, const std::string &line) {
    std::vector<Step> done;
    std::size_t start = 0;
    for (int k = 1;; k++) {
        std::size_t end = line.find("; ", start);
        std::istringstream in(line.substr(start, end == std::string::npos ? std::string::npos : end - start));
        std::string src, dst, amount, unit;
        in >> src >> dst >> amount >> unit;
        quant::Quantity q(std::stoll(amount), unit);
        try {
            client.@@qu_withdraw(«src, q»);
            done.push_back({true, src, q});
            client.@@qu_deposit(«dst, q»);
            done.push_back({false, dst, q});
        } catch (const quant::Error &e) {
            for (auto it = done.rbegin(); it != done.rend(); ++it) {
                const Step &s = *it;
                if (s.withdrew) client.@@qu_deposit(«s.reg, s.q»);
                else client.@@qu_withdraw(«s.reg, s.q»);
            }
            return std::make_pair(k, kind(e));
        }
        if (end == std::string::npos) return std::nullopt;
        start = end + 2;
    }
}

static void run() {
    auto client = quant::connect();
    std::ostringstream out;
    int n = 0;
    for (std::string line; std::getline(std::cin, line);) {
        auto failed = run_batch(client, line);
        n++;
        if (failed) out << "batch " << n << " failed at move " << failed->first << ": " << failed->second << "\n";
        else out << "batch " << n << " ok\n";
    }
    std::string after;
    for (;;) {
        auto page = client.@@qu_registers(«"", after, 100»);
        for (const auto &reg : page) {
            auto q = client.@@qu_load(«reg»);
            out << reg << " = " << q.amount << " " << q.unit << "\n";
        }
        if (page.size() < 100) break;
        after = page.back();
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
