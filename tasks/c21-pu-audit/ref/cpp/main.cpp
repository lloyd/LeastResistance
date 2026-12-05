#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "pulse.hpp"

namespace {

constexpr std::int64_t kPage = 100;

template <class Read>
std::size_t count_events(Read read) {
    std::int64_t after = 0;
    std::size_t n = 0;
    for (;;) {
        const auto page = read(after);
        n += page.size();
        if (static_cast<std::int64_t>(page.size()) < kPage) return n;
        after = page.back().id;
    }
}

void run() {
    auto client = pulse::connect();
    std::map<std::string, std::vector<std::int64_t>> on;
    for (const auto sub : client.@@pu_subscriptions()) on[client.@@pu_target(«sub»)].push_back(sub);

    std::map<std::string, std::vector<std::string>> seen;
    std::vector<std::string> names;
    bool have_names = false;

    auto report = [&](const std::string &name) -> const std::vector<std::string> & {
        auto it = seen.find(name);
        if (it != seen.end()) return it->second;
        std::vector<std::string> lines;
        try {
            const auto kind = client.@@pu_kind(«name»);
            std::string head = name + " " + kind;
            if (kind != "source") {
                head += " from";
                for (const auto &p : client.@@pu_parents(«name»)) head += " " + p;
            }
            lines.push_back(head + " emitted " + std::to_string(client.@@pu_emitted(«name»)));
            if (kind == "source") {
                std::int64_t start = 0;
                for (;;) {
                    const auto page = client.@@pu_scheduled(«name, start, kPage»);
                    start += static_cast<std::int64_t>(page.size());
                    if (static_cast<std::int64_t>(page.size()) < kPage) break;
                }
                lines.push_back("  scheduled " + std::to_string(start));
            }
            for (const auto sub : on[name]) {
                const auto p = count_events([&](std::int64_t after) { return client.@@pu_pending(«sub, after, kPage»); });
                const auto d = count_events([&](std::int64_t after) { return client.@@pu_dead_letters(«sub, after, kPage»); });
                const auto b = count_events([&](std::int64_t after) { return client.@@pu_backlog(«sub, after, kPage»); });
                std::ostringstream l;
                l << "  sub " << sub << " pending " << p << " dead " << d << " backlog " << b;
                lines.push_back(l.str());
            }
        } catch (const pulse::NotFound &) {
            lines = {name + " missing"};
        } catch (const pulse::Invalid &) {
            lines = {name + " invalid"};
        }
        return seen[name] = lines;
    };

    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string q;
        if (!(in >> q)) continue;
        std::vector<std::string> list{q};
        if (q == "*") {
            if (!have_names) {
                names = client.@@pu_streams();
                have_names = true;
            }
            list = names;
        }
        for (const auto &name : list)
            for (const auto &l : report(name)) out << l << "\n";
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
