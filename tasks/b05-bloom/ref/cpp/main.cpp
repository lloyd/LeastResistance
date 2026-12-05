#include <cstdint>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

static std::vector<uint64_t> positions(const std::string& w, uint64_t m, int k) {
    uint64_t h1 = 0xCBF29CE484222325ULL;
    for (unsigned char c : w) h1 = (h1 ^ c) * 0x100000001B3ULL;
    uint64_t z = h1 + 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    uint64_t h2 = (z ^ (z >> 31)) | 1;
    std::vector<uint64_t> ps;
    for (uint64_t i = 0; i < static_cast<uint64_t>(k); i++) ps.push_back((h1 + i * h2) % m);
    return ps;
}

int main() {
    std::ios::sync_with_stdio(false);
    uint64_t m = 0;
    int k = 0, q = 0;
    std::cin >> m >> k >> q;
    std::vector<uint8_t> bits((m + 7) / 8);
    long ones = 0;
    std::string op, w;
    while (q-- > 0 && std::cin >> op) {
        if (op == "count") {
            std::cout << ones << '\n';
        } else if (op == "dump") {
            std::string hex;
            char buf[3];
            for (uint8_t b : bits) {
                std::snprintf(buf, sizeof buf, "%02x", b);
                hex += buf;
            }
            std::cout << hex << '\n';
        } else {
            std::cin >> w;
            int fresh = 0;
            bool hit = true;
            for (uint64_t p : positions(w, m, k)) {
                auto bit = static_cast<uint8_t>(1u << (p & 7));
                if (bits[p >> 3] & bit) continue;
                hit = false;
                if (op == "add") {
                    bits[p >> 3] |= bit;
                    fresh++;
                }
            }
            if (op == "add") {
                ones += fresh;
                std::cout << fresh << '\n';
            } else {
                std::cout << (hit ? "maybe\n" : "no\n");
            }
        }
    }
}
