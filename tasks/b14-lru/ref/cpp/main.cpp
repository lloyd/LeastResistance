#include <cstdint>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    std::size_t cap = 0;
    int q = 0;
    std::cin >> cap >> q;
    // Node 0 is the sentinel: nxt[0] is the most recently used entry, prv[0] the least.
    std::vector<int64_t> keys{0}, vals{0};
    std::vector<std::size_t> prv{0}, nxt{0};
    std::unordered_map<int64_t, std::size_t> where;
    auto unlink = [&](std::size_t i) {
        nxt[prv[i]] = nxt[i];
        prv[nxt[i]] = prv[i];
    };
    auto to_front = [&](std::size_t i) {
        prv[i] = 0;
        nxt[i] = nxt[0];
        prv[nxt[0]] = i;
        nxt[0] = i;
    };
    auto evict = [&] {
        while (where.size() > cap) {
            std::size_t i = prv[0];
            unlink(i);
            where.erase(keys[i]);
            std::cout << "evict " << keys[i] << ' ' << vals[i] << '\n';
        }
    };
    std::string op;
    while (q-- > 0 && std::cin >> op) {
        if (op == "dump") {
            std::cout << "cache:";
            for (std::size_t i = nxt[0]; i != 0; i = nxt[i]) std::cout << ' ' << keys[i] << '=' << vals[i];
            std::cout << '\n';
            continue;
        }
        int64_t k = 0, v = 0;
        std::cin >> k;
        if (op == "put" || op == "add") std::cin >> v;
        if (op == "cap") {
            cap = static_cast<std::size_t>(k);
            evict();
            continue;
        }
        auto it = where.find(k);
        if (op == "put") {
            std::size_t i = 0;
            if (it == where.end()) {
                i = keys.size();
                where[k] = i;
                keys.push_back(k);
                vals.push_back(v);
                prv.push_back(0);
                nxt.push_back(0);
            } else {
                i = it->second;
                vals[i] = v;
                unlink(i);
            }
            to_front(i);
            evict();
        } else if (it == where.end()) {
            std::cout << "miss\n";
        } else if (op == "del") {
            unlink(it->second);
            where.erase(it);
            std::cout << "deleted\n";
        } else {
            std::size_t i = it->second;
            if (op == "add") vals[i] += v;
            if (op != "peek") {
                unlink(i);
                to_front(i);
            }
            std::cout << vals[i] << '\n';
        }
    }
}
