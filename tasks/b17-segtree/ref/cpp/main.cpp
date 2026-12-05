#include <algorithm>
#include <climits>
#include <iostream>
#include <string>
#include <vector>

struct SegTree {
    int n;
    std::vector<long long> sum, mn, tag;
    std::vector<bool> is_set;

    explicit SegTree(const std::vector<long long> &a)
        : n(int(a.size())), sum(4 * a.size()), mn(4 * a.size()), tag(4 * a.size()), is_set(4 * a.size()) {
        build(1, 0, n - 1, a);
    }

    void pull(size_t k) {
        sum[k] = sum[2 * k] + sum[2 * k + 1];
        mn[k] = std::min(mn[2 * k], mn[2 * k + 1]);
    }

    void build(size_t k, int lo, int hi, const std::vector<long long> &a) {
        if (lo == hi) {
            sum[k] = mn[k] = a[lo];
            return;
        }
        int mid = (lo + hi) / 2;
        build(2 * k, lo, mid, a);
        build(2 * k + 1, mid + 1, hi, a);
        pull(k);
    }

    void apply(size_t k, int len, bool set, long long v) {
        if (set) {
            sum[k] = v * len;
            mn[k] = tag[k] = v;
            is_set[k] = true;
        } else {
            sum[k] += v * len;
            mn[k] += v;
            tag[k] += v;
        }
    }

    void push(size_t k, int lo, int mid, int hi) {
        if (is_set[k] || tag[k]) {
            apply(2 * k, mid - lo + 1, is_set[k], tag[k]);
            apply(2 * k + 1, hi - mid, is_set[k], tag[k]);
            is_set[k] = false;
            tag[k] = 0;
        }
    }

    void update(int l, int r, bool set, long long v, size_t k = 1, int lo = 0, int hi = -1) {
        if (hi < 0) hi = n - 1;
        if (r < lo || hi < l) return;
        if (l <= lo && hi <= r) return apply(k, hi - lo + 1, set, v);
        int mid = (lo + hi) / 2;
        push(k, lo, mid, hi);
        update(l, r, set, v, 2 * k, lo, mid);
        update(l, r, set, v, 2 * k + 1, mid + 1, hi);
        pull(k);
    }

    void query(int l, int r, long long &s, long long &m, size_t k = 1, int lo = 0, int hi = -1) {
        if (hi < 0) hi = n - 1;
        if (r < lo || hi < l) return;
        if (l <= lo && hi <= r) {
            s += sum[k];
            m = std::min(m, mn[k]);
            return;
        }
        int mid = (lo + hi) / 2;
        push(k, lo, mid, hi);
        query(l, r, s, m, 2 * k, lo, mid);
        query(l, r, s, m, 2 * k + 1, mid + 1, hi);
    }
};

int main() {
    std::ios::sync_with_stdio(false);
    int n = 0, q = 0;
    std::cin >> n >> q;
    std::vector<long long> a(n);
    for (auto &x : a) std::cin >> x;
    SegTree t(a);
    std::string op;
    for (int l = 0, r = 0; q-- > 0 && std::cin >> op >> l >> r;) {
        if (op == "add" || op == "set") {
            long long v = 0;
            std::cin >> v;
            t.update(l, r, op == "set", v);
        } else {
            long long s = 0, m = LLONG_MAX;
            t.query(l, r, s, m);
            std::cout << (op == "sum" ? s : m) << '\n';
        }
    }
}
