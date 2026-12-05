#include <algorithm>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

#include "pulse.hpp"

namespace {

constexpr std::int64_t kPage = 100;

std::string kind_of(const pulse::Error &e) {
    if (dynamic_cast<const pulse::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const pulse::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const pulse::Conflict *>(&e)) return "conflict";
    return "retryable";
}

void run() {
    std::string stream;
    std::int64_t ticks = 0, rounds = 0;
    std::map<std::int64_t, std::int64_t> flaky;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string op;
        in >> op;
        if (op == "watch") {
            in >> stream;
        } else if (op == "flaky") {
            std::int64_t v = 0, t = 0;
            in >> v >> t;
            flaky[v] = t;
        } else if (op == "run") {
            in >> ticks;
        } else if (op == "rounds") {
            in >> rounds;
        }
    }
    auto client = pulse::connect();
    std::map<std::int64_t, std::int64_t> tries;
    std::int64_t handled = 0, failed = 0, top = 0;
    bool any = false;
    pulse::Callback handler = [&](const pulse::Event &ev) {
        const auto n = ++tries[ev.id];
        auto it = flaky.find(ev.value);
        if (it != flaky.end() && n <= it->second) {
            failed++;
            return false;
        }
        handled++;
        top = any ? std::max(top, ev.id) : ev.id;
        any = true;
        return true;
    };

    std::int64_t sub = 0;
    try {
        sub = client.@@pu_subscribe(«stream, handler»);
    } catch (const pulse::Error &e) {
        std::cout << "error " << kind_of(e) << "\n";
        return;
    }
    std::ostringstream out;
    out << "watching " << stream << " as " << sub << "\n";
    const auto emitted = client.@@pu_advance(«ticks»);
    out << "run emitted " << emitted << " handled " << handled << " failed " << failed << "\n";
    auto left = failed;
    for (std::int64_t k = 1; k <= rounds && left > 0; k++) {
        const auto moved = client.@@pu_redrive(«sub»);
        left -= moved;
        out << "round " << k << " moved " << moved << " left " << left << "\n";
    }
    if (left > 0) {
        std::int64_t after = 0;
        for (;;) {
            const auto page = client.@@pu_dead_letters(«sub, after, kPage»);
            for (const auto &e : page) out << "dead " << e.id << " " << e.tick << " " << e.value << "\n";
            if (static_cast<std::int64_t>(page.size()) < kPage) break;
            after = page.back().id;
        }
        out << "purged " << client.@@pu_purge(«sub») << "\n";
    }
    const std::int64_t acked = any ? client.@@pu_ack(«sub, top») : 0;
    out << "acked " << acked << "\n";
    client.@@pu_unsubscribe(«sub»);
    out << "closed " << sub << "\n";
    std::cout << out.str();
}

}  // namespace

int main() {
    try {
        run();
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
