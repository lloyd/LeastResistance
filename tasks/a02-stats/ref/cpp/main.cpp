#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <limits>

int main() {
    long long n = 0, x = 0, s = 0;
    long long mn = std::numeric_limits<long long>::max(), mx = std::numeric_limits<long long>::min();
    std::cin >> n;
    for (long long i = 0; i < n && std::cin >> x; i++) {
        s += x;
        mn = std::min(mn, x);
        mx = std::max(mx, x);
    }
    long long r = (200 * std::llabs(s) + n) / (2 * n);
    std::printf("sum %lld\nmin %lld\nmax %lld\nmean %s%lld.%02lld\n", s, mn, mx, s < 0 && r > 0 ? "-" : "",
                r / 100, r % 100);
}
