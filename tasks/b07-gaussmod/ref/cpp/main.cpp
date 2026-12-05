#include <cstdint>
#include <iostream>
#include <utility>
#include <vector>

static int64_t power(int64_t b, int64_t e, int64_t p) {
    int64_t r = 1;
    for (; e; e >>= 1, b = b * b % p)
        if (e & 1) r = r * b % p;
    return r;
}

static void print(const std::vector<int64_t>& v) {
    for (size_t j = 0; j < v.size(); j++) std::cout << (j ? " " : "") << v[j];
    std::cout << '\n';
}

int main() {
    std::ios::sync_with_stdio(false);
    int64_t p = 0;
    int n = 0, m = 0;
    std::cin >> p >> n >> m;
    std::vector a(n, std::vector<int64_t>(m + 1));
    for (auto& row : a)
        for (auto& v : row) {
            std::cin >> v;
            v = (v % p + p) % p;
        }
    std::vector<int> piv;
    for (int c = 0; c <= m; c++) {
        size_t r = piv.size();
        size_t k = r;
        while (k < a.size() && a[k][c] == 0) k++;
        if (k == a.size()) continue;
        std::swap(a[k], a[r]);
        int64_t inv = power(a[r][c], p - 2, p);
        for (auto& v : a[r]) v = v * inv % p;
        for (size_t i = 0; i < a.size(); i++) {
            int64_t f = a[i][c];
            if (i == r || f == 0) continue;
            for (int j = 0; j <= m; j++) a[i][j] = ((a[i][j] - f * a[r][j]) % p + p) % p;
        }
        piv.push_back(c);
    }
    int rank = static_cast<int>(piv.size());
    if (rank > 0 && piv.back() == m) {
        std::cout << "rank " << rank - 1 << "\nnone\n";
        return 0;
    }
    std::cout << "rank " << rank << '\n' << (rank == m ? "unique" : "many") << '\n';
    std::vector<int64_t> x(m);
    for (int i = 0; i < rank; i++) x[piv[i]] = a[i][m];
    print(x);
    for (int f = 0, r = 0; f < m; f++) {
        if (r < rank && piv[r] == f) {
            r++;
            continue;
        }
        for (int j = 0; j < m; j++) x[j] = j == f;
        for (int i = 0; i < rank; i++) x[piv[i]] = (p - a[i][f]) % p;
        print(x);
    }
}
