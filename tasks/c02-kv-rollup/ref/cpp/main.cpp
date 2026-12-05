#include <cstdint>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "kvtape.hpp"

static void run() {
    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);)
        if (line.find_first_not_of(" \t\r") != std::string::npos) lines.push_back(line);
    auto client = kvtape::connect();
    std::ostringstream out;

    std::istringstream head(lines.at(0));
    std::string word;
    head >> word;
    std::vector<std::string> tapes;
    for (std::string name; head >> name;) {
        try {
            client.@@open(«name»);
            tapes.push_back(name);
        } catch (const kvtape::NotFound &) {
            out << name << " missing\n";
        } catch (const kvtape::Invalid &) {
            out << name << " invalid\n";
        }
    }

    for (std::size_t i = 1; i < lines.size(); i++) {
        std::istringstream in(lines[i]);
        std::string cmd, prefix;
        in >> cmd >> prefix;
        std::map<std::string, std::pair<std::int64_t, std::int64_t>> totals;
        for (const auto &tape : tapes) {
            std::string after;
            for (;;) {
                auto page = client.@@scan(«tape, prefix, after, 100»);
                for (const auto &[k, v] : page) {
                    auto &t = totals[k];
                    t.first += v;
                    t.second++;
                }
                if (page.size() < 100) break;
                after = page.back().first;
            }
        }
        std::int64_t grand = 0;
        for (const auto &[k, t] : totals) {
            out << k << " " << t.first << " " << t.second << "\n";
            grand += t.first;
        }
        out << "matched " << totals.size() << " total " << grand << "\n";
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
