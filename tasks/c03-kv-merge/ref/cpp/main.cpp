#include <algorithm>
#include <cstdint>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "kvtape.hpp"

using Rows = std::vector<std::pair<std::string, std::int64_t>>;

static Rows read_all(kvtape::Client &client, const std::string &tape, const std::string &prefix) {
    Rows rows;
    std::string after;
    for (;;) {
        auto page = client.@@scan(«tape, prefix, after, 100»);
        rows.insert(rows.end(), page.begin(), page.end());
        if (page.size() < 100) return rows;
        after = page.back().first;
    }
}

static std::int64_t merged(const std::string &rule, std::int64_t cur, std::int64_t src) {
    if (rule == "keep") return cur;
    if (rule == "take") return src;
    if (rule == "sum") return cur + src;
    return std::max(cur, src);
}

static void job(kvtape::Client &client, const std::vector<std::string> &f, std::ostream &out) {
    const std::string &cmd = f[0], &src = f[1], &dst = f[2], &rule = f[3];
    const std::string prefix = f.size() > 4 ? f[4] : "";
    Rows rows;
    try {
        rows = read_all(client, src, prefix);
    } catch (const kvtape::NotFound &) {
        out << src << " missing\n";
        return;
    } catch (const kvtape::Invalid &) {
        out << src << " invalid\n";
        return;
    }
    std::map<std::string, std::int64_t> have;
    try {
        for (auto &[k, v] : read_all(client, dst, prefix)) have.emplace(k, v);
    } catch (const kvtape::NotFound &) {
        client.@@create(«dst»);
        out << "created " << dst << "\n";
    } catch (const kvtape::Invalid &) {
        out << dst << " invalid\n";
        return;
    }
    int added = 0, updated = 0, same = 0;
    std::vector<std::string> taken;
    for (const auto &[k, v] : rows) {
        auto it = have.find(k);
        if (it == have.end()) {
            client.@@put(«dst, k, v»);
            added++;
        } else if (auto next = merged(rule, it->second, v); next == it->second) {
            same++;
        } else {
            try {
                client.@@put(«dst, k, next»);
            } catch (const kvtape::Invalid &) {
                continue;
            }
            updated++;
        }
        taken.push_back(k);
    }
    std::int64_t dropped = added + updated > 0 ? client.@@compact(«dst») : 0;
    out << cmd << " " << src << " " << dst << " added " << added << " updated " << updated << " unchanged " << same
        << " rejected " << rows.size() - taken.size() << " dropped " << dropped;
    if (cmd == "drain") {
        for (const auto &k : taken) client.@@remove(«src, k»);
        out << " cleared " << (taken.empty() ? 0 : client.@@compact(«src»));
    }
    out << "\n";
}

static void run() {
    auto client = kvtape::connect();
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (!f.empty()) job(client, f, out);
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
