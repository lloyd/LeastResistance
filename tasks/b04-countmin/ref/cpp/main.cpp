#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

constexpr uint64_t GOLDEN = 0x9E3779B97F4A7C15ULL;

static uint64_t mix64(uint64_t z) {
    z += GOLDEN;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

int main() {
    std::ios::sync_with_stdio(false);
    size_t d = 0;
    uint64_t w = 0, seed = 0;
    int q = 0;
    std::string mode, op;
    std::cin >> d >> w >> seed >> mode >> q;
    std::vector<uint64_t> seeds(d);
    for (size_t j = 0; j < d; j++) seeds[j] = mix64(seed + j * GOLDEN);
    std::vector<std::vector<int64_t>> rows(d, std::vector<int64_t>(w));
    std::vector<int64_t*> cell(d);
    while (q-- > 0 && std::cin >> op) {
        if (op == "dump") {
            for (const auto& r : rows)
                for (size_t c = 0; c < w; c++) std::cout << r[c] << (c + 1 < w ? ' ' : '\n');
            continue;
        }
        uint64_t x = 0;
        std::cin >> x;
        int64_t est = INT64_MAX;
        for (size_t j = 0; j < d; j++) {
            cell[j] = &rows[j][mix64(x ^ seeds[j]) % w];
            est = std::min(est, *cell[j]);
        }
        if (op == "est") {
            std::cout << est << '\n';
            continue;
        }
        int64_t c = 0;
        std::cin >> c;
        for (int64_t* p : cell) *p = mode == "plain" ? *p + c : std::max(*p, est + c);
    }
}
