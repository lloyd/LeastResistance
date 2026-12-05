#include <algorithm>
#include <iostream>
#include <numeric>
#include <utility>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    int n = 0, m = 0;
    std::cin >> n >> m;
    std::vector<int> eu(m), ev(m), ord(m);
    std::vector<long long> ew(m);
    for (int i = 0; i < m; i++) std::cin >> eu[i] >> ev[i] >> ew[i];
    std::iota(ord.begin(), ord.end(), 0);
    std::sort(ord.begin(), ord.end(), [&](int i, int j) { return std::pair(ew[i], i) < std::pair(ew[j], j); });
    std::vector<int> parent(n + 1), size(n + 1, 1), chosen;
    std::iota(parent.begin(), parent.end(), 0);
    auto find = [&](int x) {
        int r = x;
        while (parent[r] != r) r = parent[r];
        while (parent[x] != r) x = std::exchange(parent[x], r);
        return r;
    };
    long long total = 0;
    for (int i : ord) {
        int a = find(eu[i]), b = find(ev[i]);
        if (a == b) continue;
        if (size[a] < size[b] || (size[a] == size[b] && a > b)) std::swap(a, b);
        parent[b] = a;
        size[a] += size[b];
        total += ew[i];
        chosen.push_back(i + 1);
    }
    std::cout << "weight " << total << "\ncomponents " << n - static_cast<int>(chosen.size()) << "\nedges";
    for (int i : chosen) std::cout << ' ' << i;
    std::cout << "\nparent";
    for (int v = 1; v <= n; v++) std::cout << ' ' << parent[v];
    std::cout << '\n';
}
