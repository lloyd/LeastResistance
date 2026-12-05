#include <iostream>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    size_t n = 0, q = 0;
    long long x = 0;
    std::cin >> n;
    std::vector<long long> a(n);
    for (auto &v : a) std::cin >> v;
    auto bound = [&](long long x, bool le) {
        size_t lo = 0, hi = n;
        while (lo < hi) {
            size_t m = (lo + hi) / 2;
            if (a[m] < x || (le && a[m] == x)) lo = m + 1;
            else hi = m;
        }
        return lo;
    };
    for (std::cin >> q; q-- > 0 && std::cin >> x;) std::cout << bound(x, false) << ' ' << bound(x, true) << '\n';
}
