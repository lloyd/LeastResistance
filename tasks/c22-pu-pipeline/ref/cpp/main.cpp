#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "pulse.hpp"

namespace {

std::string kind_of(const pulse::Error &e) {
    if (dynamic_cast<const pulse::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const pulse::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const pulse::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const pulse::Retryable *>(&e)) return "retryable";
    throw e;
}

std::int64_t num(const std::string &s) { return std::stoll(s); }

void run() {
    auto client = pulse::connect();
    std::ostringstream out;
    std::map<std::int64_t, std::int64_t> last;
    std::vector<std::int64_t> mine;

    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string op;
        std::vector<std::string> a;
        if (!(in >> op)) continue;
        for (std::string w; in >> w;) a.push_back(w);
        try {
            if (op == "source") {
                client.@@pu_open_source(«a.at(0)»);
                out << "ok\n";
            } else if (op == "map") {
                client.@@pu_map(«a.at(0), a.at(1), num(a.at(2)), num(a.at(3))»);
                out << "ok\n";
            } else if (op == "filter") {
                client.@@pu_filter(«a.at(0), a.at(1), num(a.at(2)), num(a.at(3))»);
                out << "ok\n";
            } else if (op == "window") {
                client.@@pu_window(«a.at(0), a.at(1), num(a.at(2))»);
                out << "ok\n";
            } else if (op == "debounce") {
                client.@@pu_debounce(«a.at(0), a.at(1), num(a.at(2))»);
                out << "ok\n";
            } else if (op == "merge") {
                client.@@pu_merge(«a.at(0), a.at(1), a.at(2)»);
                out << "ok\n";
            } else if (op == "watch") {
                auto id = std::make_shared<std::int64_t>(0);
                pulse::Callback watcher = [id, &out, &last](const pulse::Event &ev) {
                    out << "got " << *id << " " << ev.id << " " << ev.tick << " " << ev.value << "\n";
                    last[*id] = ev.id;
                    return true;
                };
                *id = client.@@pu_subscribe(«a.at(0), watcher»);
                mine.push_back(*id);
                out << "watching " << a.at(0) << " as " << *id << "\n";
            } else if (op == "publish") {
                const auto id = client.@@pu_publish(«a.at(0), num(a.at(1))»);
                out << "published " << id << "\n";
            } else if (op == "run") {
                const auto n = client.@@pu_advance(«num(a.at(0))»);
                out << "emitted " << n << "\n";
            }
        } catch (const pulse::Error &e) {
            out << "error " << kind_of(e) << "\n";
        }
    }
    for (const auto sub : mine) {
        auto it = last.find(sub);
        const std::int64_t acked = it == last.end() ? 0 : client.@@pu_ack(«sub, it->second»);
        out << sub << " acked " << acked << "\n";
        client.@@pu_unsubscribe(«sub»);
        out << sub << " closed\n";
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
