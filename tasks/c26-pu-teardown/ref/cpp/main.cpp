#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "pulse.hpp"

namespace {

constexpr int kTries = 3;

void visit(pulse::Client &client, const std::string &name, const std::vector<std::string> &kids,
           std::set<std::string> &seen, std::vector<std::string> &order) {
    seen.insert(name);
    for (const auto &child : kids)
        if (!seen.count(child)) visit(client, child, client.@@pu_children(«child»), seen, order);
    order.push_back(name);
}

std::string clean(pulse::Client &client, std::int64_t sub) {
    const auto skipped = client.@@pu_skip_backlog(«sub»);
    auto failed = std::make_shared<int>(0);
    pulse::Callback handler = [failed](const pulse::Event &ev) {
        if (ev.value >= 0) return true;
        ++*failed;
        return false;
    };
    client.@@pu_attach(«sub, handler»);
    std::int64_t moved = 0;
    bool done = false;
    for (int k = 0; k < kTries && !done; k++) {
        try {
            moved = client.@@pu_redrive(«sub»);
            done = true;
        } catch (const pulse::Retryable &) {
            done = false;
        }
    }
    const std::int64_t purged = !done || *failed > 0 ? client.@@pu_purge(«sub») : 0;
    const auto acked = client.@@pu_ack(«sub, std::numeric_limits<std::int64_t>::max()»);
    client.@@pu_unsubscribe(«sub»);
    std::ostringstream line;
    line << "  sub " << sub << " skipped " << skipped;
    if (done) line << " redriven " << moved;
    else line << " stalled";
    line << " purged " << purged << " acked " << acked << "\n";
    return line.str();
}

void run() {
    auto client = pulse::connect();
    std::map<std::string, std::vector<std::int64_t>> on;
    for (const auto sub : client.@@pu_subscriptions()) on[client.@@pu_target(«sub»)].push_back(sub);
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string name;
        if (!(in >> name)) continue;
        std::vector<std::string> kids;
        try {
            kids = client.@@pu_children(«name»);
        } catch (const pulse::NotFound &) {
            out << name << " missing\n";
            continue;
        } catch (const pulse::Invalid &) {
            out << name << " invalid\n";
            continue;
        }
        out << "teardown " << name << "\n";
        std::set<std::string> seen;
        std::vector<std::string> order;
        visit(client, name, kids, seen, order);
        for (const auto &stream : order) {
            for (const auto sub : on[stream]) out << clean(client, sub);
            client.@@pu_drop_stream(«stream»);
            out << "  dropped " << stream << "\n";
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
