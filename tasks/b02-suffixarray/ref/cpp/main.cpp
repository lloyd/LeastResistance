#include <algorithm>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    long long n = 0;
    std::string s;
    std::cin >> n >> s;
    std::vector<long long> sa(n), rank(s.begin(), s.end()), key(n), lcp(n);
    std::iota(sa.begin(), sa.end(), 0);
    for (long long k = 1;; k *= 2) {
        // Byte values reach 122, so the multiplier must exceed both n and 123.
        for (long long i = 0; i < n; i++) key[i] = rank[i] * (n + 128) + (i + k < n ? rank[i + k] + 1 : 0);
        std::sort(sa.begin(), sa.end(), [&](long long a, long long b) { return key[a] < key[b]; });
        rank[sa[0]] = 0;
        for (long long i = 1; i < n; i++) rank[sa[i]] = rank[sa[i - 1]] + (key[sa[i]] != key[sa[i - 1]]);
        if (rank[sa[n - 1]] == n - 1) break;
    }
    for (long long i = 0, h = 0; i < n; i++) {
        if (rank[i] == 0) {
            h = 0;
            continue;
        }
        long long j = sa[rank[i] - 1];
        while (i + h < n && j + h < n && s[i + h] == s[j + h]) h++;
        lcp[rank[i]] = h;
        if (h > 0) h--;
    }
    std::cout << n * (n + 1) / 2 - std::accumulate(lcp.begin(), lcp.end(), 0LL) << '\n';
    for (long long i = 0; i < n; i++) std::cout << sa[i] << (i + 1 < n ? ' ' : '\n');
    for (long long i = 0; i < n; i++) std::cout << lcp[i] << (i + 1 < n ? ' ' : '\n');
}
