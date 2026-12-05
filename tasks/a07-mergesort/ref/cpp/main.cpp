#include <algorithm>
#include <iostream>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    size_t n = 0;
    std::cin >> n;
    std::vector<long long> a(n), b(n);
    for (auto &x : a) std::cin >> x;
    long long inv = 0;
    for (size_t w = 1; w < n; w *= 2) {
        for (size_t lo = 0; lo < n; lo += 2 * w) {
            size_t mid = std::min(lo + w, n), hi = std::min(lo + 2 * w, n), i = lo, j = mid, k = lo;
            while (i < mid && j < hi) {
                if (a[j] < a[i]) {
                    inv += static_cast<long long>(mid - i);
                    b[k++] = a[j++];
                } else {
                    b[k++] = a[i++];
                }
            }
            while (i < mid) b[k++] = a[i++];
            while (j < hi) b[k++] = a[j++];
        }
        a.swap(b);
    }
    std::cout << inv << '\n';
    for (size_t i = 0; i < n; i++) std::cout << a[i] << (i + 1 < n ? ' ' : '\n');
}
