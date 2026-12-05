#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "pulse.hpp"

namespace {

constexpr int kTries = 3;

std::string kind_of(const pulse::Error &e) {
    if (dynamic_cast<const pulse::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const pulse::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const pulse::Conflict *>(&e)) return "conflict";
    return "retryable";
}

std::int64_t num(const std::string &s) { return std::stoll(s); }

// Calls f until it stops throwing Retryable, at most kTries times; returns its
// result and the number of calls made.
template <class F>
std::pair<std::int64_t, int> retried(F f) {
    for (int k = 1;; k++) {
        try {
            return {f(), k};
        } catch (const pulse::Retryable &) {
            if (k == kTries) throw;
        }
    }
}

void run() {
    auto client = pulse::connect();
    std::ostringstream out;
    auto handler_for = [&out](std::shared_ptr<std::int64_t> id) {
        return pulse::Callback([&out, id](const pulse::Event &ev) {
            const bool ok = ev.value >= 0;
            out << "got " << *id << " " << ev.id << " " << ev.value << (ok ? " ok\n" : " fail\n");
            return ok;
        });
    };

    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string op;
        std::vector<std::string> a;
        if (!(in >> op)) continue;
        for (std::string w; in >> w;) a.push_back(w);
        try {
            if (op == "watch") {
                auto id = std::make_shared<std::int64_t>(0);
                *id = client.@@pu_subscribe(«a.at(0), handler_for(id)»);
                out << "watching " << a.at(0) << " as " << *id << "\n";
            } else if (op == "attach") {
                auto id = std::make_shared<std::int64_t>(num(a.at(0)));
                const auto n = client.@@pu_attach(«*id, handler_for(id)»);
                out << "attached " << *id << " handled " << n << "\n";
            } else if (op == "detach") {
                client.@@pu_detach(«num(a.at(0))»);
                out << "detached " << a.at(0) << "\n";
            } else if (op == "status") {
                const auto sub = num(a.at(0));
                const auto target = client.@@pu_target(«sub»);
                const bool attached = client.@@pu_attached(«sub»);
                out << sub << " on " << target << (attached ? " attached\n" : " detached\n");
            } else if (op == "publish") {
                const auto [id, k] = retried([&] { return client.@@pu_publish(«a.at(0), num(a.at(1))»); });
                out << "published " << id << " tries " << k << "\n";
            } else if (op == "at") {
                client.@@pu_schedule(«a.at(0), num(a.at(1)), num(a.at(2))»);
                out << "scheduled\n";
            } else if (op == "cancel") {
                const auto n = client.@@pu_cancel_scheduled(«a.at(0), num(a.at(1))»);
                out << "cancelled " << n << "\n";
            } else if (op == "run") {
                const auto n = client.@@pu_advance(«num(a.at(0))»);
                out << "emitted " << n << "\n";
            } else if (op == "next") {
                try {
                    const auto t = client.@@pu_next_due();
                    out << "next " << t << "\n";
                } catch (const pulse::NotFound &) {
                    out << "next none\n";
                }
            } else if (op == "now") {
                const auto t = client.@@pu_now();
                out << "now " << t << "\n";
            } else if (op == "redrive") {
                const auto sub = num(a.at(0));
                const auto [moved, k] = retried([&] { return client.@@pu_redrive(«sub»); });
                out << "redriven " << sub << " moved " << moved << " tries " << k << "\n";
            } else if (op == "nack") {
                client.@@pu_nack(«num(a.at(0)), num(a.at(1))»);
                out << "nacked\n";
            } else if (op == "ack") {
                const auto n = client.@@pu_ack(«num(a.at(0)), std::numeric_limits<std::int64_t>::max()»);
                out << "acked " << n << "\n";
            }
        } catch (const pulse::Retryable &) {
            out << "gave up after " << kTries << " tries\n";
        } catch (const pulse::Error &e) {
            out << "error " << kind_of(e) << "\n";
        }
    }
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
