#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::size_t q = 0;
    std::cin >> q;

    // A vector would make every lookup by name and every insertion in the
    // middle O(n); a linked list over slots, found through a hash map, makes
    // each command O(1). Slot 0 is the sentinel before the first track and
    // after the last; a name keeps its slot after deletion.
    std::unordered_map<std::string, std::size_t> slot;
    slot.reserve(2 * q);
    std::vector<std::string> names{""};
    std::vector<std::size_t> nxt(q + 1), prv(q + 1);
    auto slot_of = [&](const std::string& name) {
        auto [it, fresh] = slot.try_emplace(name, names.size());
        if (fresh) names.push_back(name);
        return it->second;
    };
    auto link_after = [&](std::size_t x, std::size_t y) {
        std::size_t z = nxt[y];
        nxt[y] = x;
        prv[x] = y;
        nxt[x] = z;
        prv[z] = x;
    };
    auto unlink = [&](std::size_t x) {
        nxt[prv[x]] = nxt[x];
        prv[nxt[x]] = prv[x];
    };

    std::string out, op, name, arg;
    for (std::size_t n = 0; n < q; n++) {
        std::cin >> op >> name;
        std::size_t x = slot_of(name);
        if (op == "add") {
            link_after(x, prv[0]);
        } else if (op == "ins") {
            std::cin >> arg;
            link_after(x, slot.at(arg));
        } else if (op == "del") {
            unlink(x);
        } else if (op == "mv") {
            std::cin >> arg;
            std::size_t y = slot.at(arg);
            if (prv[x] != y) {
                unlink(x);
                link_after(x, y);
            }
        } else if (op == "top") {
            unlink(x);
            link_after(x, 0);
        } else {
            int k = 0;
            std::cin >> k;
            for (std::size_t s = x; s != 0 && k > 0; s = nxt[s], k--) {
                if (s != x) out += ' ';
                out += names[s];
            }
            out += '\n';
        }
    }
    std::size_t count = 0;
    for (std::size_t s = nxt[0]; s != 0; s = nxt[s]) count++;
    out += std::to_string(count);
    out += '\n';
    for (std::size_t s = nxt[0]; s != 0; s = nxt[s]) {
        out += names[s];
        out += '\n';
    }
    std::cout << out;
}
