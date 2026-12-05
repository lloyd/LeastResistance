#include <array>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

constexpr int MAXLEVEL = 8;

struct Node {
    long long key = 0;
    int level = MAXLEVEL;
    std::array<int, MAXLEVEL> next{};
};

int main() {
    std::ios::sync_with_stdio(false);
    uint64_t state = 0;
    int q = 0;
    std::cin >> state >> q;
    auto draw = [&state] {
        uint64_t z = state += 0x9E3779B97F4A7C15u;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9u;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBu;
        return z ^ (z >> 31);
    };
    // Node 0 is the head; a link to 0 marks the end of a list.
    std::vector<Node> nodes(1);
    std::string op;
    long long k = 0;
    while (q-- > 0 && std::cin >> op) {
        if (op == "dump") {
            int h = MAXLEVEL;
            while (h && !nodes[0].next[h - 1]) h--;
            if (!h) std::cout << "empty\n";
            for (int lv = h - 1; lv >= 0; lv--) {
                std::cout << 'L' << lv + 1 << ':';
                for (int x = nodes[0].next[lv]; x; x = nodes[x].next[lv]) std::cout << ' ' << nodes[x].key;
                std::cout << '\n';
            }
            continue;
        }
        std::cin >> k;
        std::array<int, MAXLEVEL> upd{};
        int x = 0, steps = 0;
        // Levels above the height are empty, so walking them adds no moves.
        for (int lv = MAXLEVEL - 1; lv >= 0; lv--) {
            for (; nodes[x].next[lv] && nodes[nodes[x].next[lv]].key < k; steps++) x = nodes[x].next[lv];
            upd[lv] = x;
        }
        int y = nodes[x].next[0];
        bool found = y && nodes[y].key == k;
        if (op == "search") {
            std::cout << (found ? "yes " : "no ") << steps << '\n';
        } else if (op == "insert" && !found) {
            int lvl = 1;
            while (lvl < MAXLEVEL && draw() >> 63) lvl++;
            y = static_cast<int>(nodes.size());
            nodes.push_back({k, lvl, {}});
            for (int lv = 0; lv < lvl; lv++) {
                nodes[y].next[lv] = nodes[upd[lv]].next[lv];
                nodes[upd[lv]].next[lv] = y;
            }
        } else if (op == "delete" && found) {
            for (int lv = 0; lv < nodes[y].level; lv++) nodes[upd[lv]].next[lv] = nodes[y].next[lv];
        }
    }
}
