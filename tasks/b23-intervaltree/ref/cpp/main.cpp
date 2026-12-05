#include <algorithm>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using Key = std::pair<long long, long long>;

struct Node {
    Key key;
    long long max;
    int h, l, r;
};

// Index 0 is the empty subtree, so its height of 0 needs no special case.
static std::vector<Node> t(1);

static void fix(int n) {
    Node &x = t[n];
    x.h = 1 + std::max(t[x.l].h, t[x.r].h);
    x.max = x.key.second;
    if (x.l) x.max = std::max(x.max, t[x.l].max);
    if (x.r) x.max = std::max(x.max, t[x.r].max);
}

static int rot_right(int n) {
    int x = t[n].l;
    t[n].l = t[x].r;
    t[x].r = n;
    fix(n);
    fix(x);
    return x;
}

static int rot_left(int n) {
    int x = t[n].r;
    t[n].r = t[x].l;
    t[x].l = n;
    fix(n);
    fix(x);
    return x;
}

static int balance(int n) {
    fix(n);
    int l = t[n].l, r = t[n].r, b = t[l].h - t[r].h;
    if (b > 1) {
        if (t[t[l].l].h < t[t[l].r].h) t[n].l = rot_left(l);
        return rot_right(n);
    }
    if (b < -1) {
        if (t[t[r].r].h < t[t[r].l].h) t[n].r = rot_right(r);
        return rot_left(n);
    }
    return n;
}

static int insert(int n, const Key &k) {
    if (!n) {
        t.push_back({k, k.second, 1, 0, 0});
        return int(t.size()) - 1;
    }
    // C++17 sequences the right operand of = first, so push_back cannot invalidate t[n].
    if (k < t[n].key)
        t[n].l = insert(t[n].l, k);
    else
        t[n].r = insert(t[n].r, k);
    return balance(n);
}

static int remove(int n, const Key &k) {
    if (k < t[n].key) {
        t[n].l = remove(t[n].l, k);
    } else if (t[n].key < k) {
        t[n].r = remove(t[n].r, k);
    } else if (!t[n].l) {
        return t[n].r;
    } else if (!t[n].r) {
        return t[n].l;
    } else {
        int s = t[n].r;
        while (t[s].l) s = t[s].l;
        t[n].key = t[s].key;
        t[n].r = remove(t[n].r, t[s].key);
    }
    return balance(n);
}

static bool contains(int n, const Key &k) {
    while (n && t[n].key != k) n = k < t[n].key ? t[n].l : t[n].r;
    return n != 0;
}

static void query(int n, long long a, long long b, std::string &out) {
    if (!n || t[n].max < a) return;
    query(t[n].l, a, b, out);
    auto [lo, hi] = t[n].key;
    if (lo > b) return;
    if (hi >= a) out += (out.empty() ? "" : " ") + std::to_string(lo) + ',' + std::to_string(hi);
    query(t[n].r, a, b, out);
}

static void pre(int n, std::string &out) {
    if (!n) return;
    out += ' ' + std::to_string(t[n].key.first) + ',' + std::to_string(t[n].key.second) + ',' +
           std::to_string(t[n].max);
    pre(t[n].l, out);
    pre(t[n].r, out);
}

int main() {
    std::ios::sync_with_stdio(false);
    int q = 0, root = 0, size = 0;
    std::string op;
    for (std::cin >> q; q-- > 0 && std::cin >> op;) {
        long long x = 0, y = 0;
        if (op == "insert" || op == "delete") {
            std::cin >> x >> y;
            bool has = contains(root, {x, y});
            if (op == "insert") {
                if (!has) root = insert(root, {x, y}), size++;
                std::cout << (has ? "exists\n" : "added\n");
            } else {
                if (has) root = remove(root, {x, y}), size--;
                std::cout << (has ? "deleted\n" : "missing\n");
            }
        } else if (op == "stab" || op == "overlap") {
            std::cin >> x;
            y = x;
            if (op == "overlap") std::cin >> y;
            std::string out;
            query(root, x, y, out);
            std::cout << (out.empty() ? "none" : out) << '\n';
        } else if (op == "size") {
            std::cout << size << '\n';
        } else {
            std::string out = "tree:";
            pre(root, out);
            std::cout << out << '\n';
        }
    }
}
