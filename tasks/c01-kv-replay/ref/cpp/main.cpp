#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "kvtape.hpp"

static void run() {
    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);)
        if (line.find_first_not_of(" \t\r") != std::string::npos) lines.push_back(line);
    std::istringstream head(lines.at(0));
    std::string word, tape;
    head >> word >> tape;
    auto client = kvtape::connect();
    std::ostringstream out;

    try {
        client.@@open(«tape»);
    } catch (const kvtape::NotFound &) {
        client.@@create(«tape»);
        out << "created " << tape << "\n";
    }

    for (std::size_t i = 1; i < lines.size(); i++) {
        std::istringstream in(lines[i]);
        std::string cmd, key, value;
        in >> cmd >> key >> value;
        try {
            if (cmd == "set") {
                out << client.@@put(«tape, key, std::stoll(value)») << "\n";
            } else if (cmd == "get") {
                out << client.@@get(«tape, key») << "\n";
            } else if (cmd == "del") {
                out << client.@@remove(«tape, key») << "\n";
            } else if (cmd == "has") {
                out << (client.@@contains(«tape, key») ? "yes" : "no") << "\n";
            } else if (cmd == "count") {
                out << client.@@size(«tape») << "\n";
            } else if (cmd == "list") {
                const std::string &prefix = key;
                std::string after;
                std::ostringstream text;
                std::size_t n = 0;
                for (;;) {
                    auto page = client.@@scan(«tape, prefix, after, 100»);
                    for (const auto &[k, v] : page) text << k << " " << v << "\n";
                    n += page.size();
                    if (page.size() < 100) break;
                    after = page.back().first;
                }
                out << text.str() << "listed " << n << "\n";
            } else if (cmd == "compact") {
                out << "dropped " << client.@@compact(«tape») << "\n";
            }
        } catch (const kvtape::NotFound &) {
            out << "missing\n";
        } catch (const kvtape::Invalid &) {
            out << "invalid\n";
        }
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
