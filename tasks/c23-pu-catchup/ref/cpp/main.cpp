#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "pulse.hpp"

namespace {

struct Tally {
    std::int64_t sub = 0, floor = 0;
    std::int64_t handled = 0, rejected = 0, total = 0, top = 0;
    bool any = false;
};

void run() {
    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);)
        if (line.find_first_not_of(" \t\r") != std::string::npos) lines.push_back(line);
    auto client = pulse::connect();
    std::ostringstream out;
    std::vector<std::shared_ptr<Tally>> attached;

    for (std::size_t i = 0; i + 1 < lines.size(); i++) {
        auto t = std::make_shared<Tally>();
        std::istringstream(lines[i]) >> t->sub >> t->floor;
        pulse::Callback handler = [t](const pulse::Event &ev) {
            if (ev.value < t->floor) {
                t->rejected++;
                return false;
            }
            t->handled++;
            t->total += ev.value;
            t->top = ev.id;
            t->any = true;
            return true;
        };
        try {
            const auto n = client.@@pu_attach(«t->sub, handler»);
            attached.push_back(t);
            out << t->sub << " attached " << n << "\n";
        } catch (const pulse::NotFound &) {
            out << t->sub << " missing\n";
        } catch (const pulse::Conflict &) {
            out << t->sub << " busy\n";
        }
    }
    std::string word;
    std::int64_t until = 0;
    std::istringstream(lines.back()) >> word >> until;
    try {
        const auto n = client.@@pu_advance_to(«until»);
        out << "clock " << until << " emitted " << n << "\n";
    } catch (const pulse::Invalid &) {
        out << "cannot advance to " << until << "\n";
    }
    for (const auto &t : attached) {
        const std::int64_t acked = t->any ? client.@@pu_ack(«t->sub, t->top») : 0;
        out << t->sub << " handled " << t->handled << " rejected " << t->rejected << " sum " << t->total << " acked "
            << acked << "\n";
        client.@@pu_detach(«t->sub»);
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
