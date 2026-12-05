#include <iostream>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    const size_t N = 2000100;
    std::vector<bool> comp(N);
    std::vector<size_t> cnt(N), primes;
    for (size_t i = 2; i < N; i++) {
        if (!comp[i]) {
            primes.push_back(i);
            for (size_t j = i * i; j < N; j += i) comp[j] = true;
        }
        cnt[i] = primes.size();
    }
    size_t q = 0, n = 0;
    for (std::cin >> q; q-- > 0 && std::cin >> n;)
        std::cout << cnt[n] << ' ' << primes[cnt[n]] - primes[cnt[n] - 1] << '\n';
}
