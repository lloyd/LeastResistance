#include <cstdint>
#include <iostream>
#include <utility>

static std::pair<uint64_t, uint64_t> fib(uint64_t n, uint64_t p) {
    if (n == 0) return {0, 1};
    auto [a, b] = fib(n >> 1, p);
    uint64_t c = a * ((2 * b + p - a) % p) % p, e = (a * a + b * b) % p;
    if (n & 1) return {e, (c + e) % p};
    return {c, e};
}

int main() {
    std::ios::sync_with_stdio(false);
    int q = 0;
    uint64_t n = 0, p = 0;
    for (std::cin >> q; q-- > 0 && std::cin >> n >> p;) std::cout << fib(n, p).first << '\n';
}
