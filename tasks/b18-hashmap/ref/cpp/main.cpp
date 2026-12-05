#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

enum State : uint8_t { EMPTY, TOMB, LIVE };

struct Slot {
    State state = EMPTY;
    int64_t key = 0, val = 0;
};

static uint64_t mix64(uint64_t z) {
    z += 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static size_t home(int64_t k, size_t m) { return mix64(static_cast<uint64_t>(k)) & (m - 1); }

static void place(std::vector<Slot>& t, int64_t k, int64_t v) {
    size_t i = home(k, t.size());
    for (size_t j = 1; t[i].state != EMPTY; j++) i = (i + j) & (t.size() - 1);
    t[i] = {LIVE, k, v};
}

int main() {
    std::ios::sync_with_stdio(false);
    std::vector<Slot> t(8);
    size_t live = 0, tomb = 0;
    int q = 0;
    std::string op;
    for (std::cin >> q; q-- > 0 && std::cin >> op;) {
        if (op == "dump") {
            std::cout << "size " << t.size() << " live " << live << " tomb " << tomb << ':';
            for (const Slot& s : t) {
                if (s.state == LIVE) std::cout << ' ' << s.key << '=' << s.val;
                else std::cout << (s.state == EMPTY ? " ." : " #");
            }
            std::cout << '\n';
            continue;
        }
        int64_t k = 0, v = 0;
        std::cin >> k;
        size_t m = t.size(), i = home(k, m), first = SIZE_MAX;
        for (size_t j = 1; t[i].state != EMPTY && !(t[i].state == LIVE && t[i].key == k); i = (i + j++) & (m - 1)) {
            if (t[i].state == TOMB && first == SIZE_MAX) first = i;
        }
        bool found = t[i].state == LIVE;
        if (op == "get") {
            if (found) std::cout << t[i].val << '\n';
            else std::cout << "missing\n";
        } else if (op == "del") {
            if (found) {
                t[i].state = TOMB;
                live--;
                tomb++;
            }
            std::cout << (found ? "deleted\n" : "missing\n");
        } else if (std::cin >> v; found) {
            t[i].val = v;
            std::cout << "updated\n";
        } else {
            if (4 * (live + tomb + 1) > 3 * m) {
                size_t size = 8;
                while (size < 2 * (live + 1)) size *= 2;
                std::vector<Slot> n(size);
                for (const Slot& s : t)
                    if (s.state == LIVE) place(n, s.key, s.val);
                place(n, k, v);
                t.swap(n);
                tomb = 0;
            } else {
                if (first != SIZE_MAX) {
                    i = first;
                    tomb--;
                }
                t[i] = {LIVE, k, v};
            }
            live++;
            std::cout << "inserted\n";
        }
    }
}
