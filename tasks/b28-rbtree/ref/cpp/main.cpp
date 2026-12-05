#include <array>
#include <iostream>
#include <string>
#include <vector>

struct Tree {
    // Node 0 is the black nil sentinel; deletion fixup reads and writes its parent.
    std::vector<long long> key{0};
    std::vector<std::array<int, 2>> ch{{0, 0}};
    std::vector<int> par{0}, sz{0};
    std::vector<bool> red{false};
    int root = 0;

    void rotate(int x, int d) {
        int y = ch[x][!d], m = ch[y][d], p = par[x];
        ch[x][!d] = m;
        if (m) par[m] = x;
        par[y] = p;
        if (!p) root = y;
        else ch[p][ch[p][1] == x] = y;
        ch[y][d] = x;
        par[x] = y;
        sz[y] = sz[x];
        sz[x] = sz[ch[x][0]] + sz[ch[x][1]] + 1;
    }

    int find(long long k) const {
        int x = root;
        while (x && key[x] != k) x = ch[x][k > key[x]];
        return x;
    }

    void transplant(int u, int v) {
        int p = par[u];
        if (!p) root = v;
        else ch[p][ch[p][1] == u] = v;
        par[v] = p;
    }

    void insert(long long k) {
        if (find(k)) return;
        int z = static_cast<int>(key.size()), p = 0;
        for (int x = root; x; x = ch[x][k > key[x]]) {
            sz[x]++;
            p = x;
        }
        key.push_back(k);
        ch.push_back({0, 0});
        par.push_back(p);
        sz.push_back(1);
        red.push_back(true);
        if (!p) root = z;
        else ch[p][k > key[p]] = z;
        while (red[par[z]]) {
            int q = par[z], g = par[q], d = ch[g][1] == q, y = ch[g][!d];
            if (red[y]) {
                red[q] = red[y] = false;
                red[g] = true;
                z = g;
            } else {
                if (z == ch[q][!d]) {
                    z = q;
                    rotate(z, d);
                }
                red[par[z]] = false;
                red[par[par[z]]] = true;
                rotate(par[par[z]], !d);
            }
        }
        red[root] = false;
    }

    void erase(long long k) {
        int z = find(k), y = z, x = 0;
        if (!z) return;
        if (ch[z][0] && ch[z][1])
            for (y = ch[z][1]; ch[y][0];) y = ch[y][0];
        for (int a = par[y]; a; a = par[a]) sz[a]--;
        bool black = !red[y];
        if (!ch[z][0] || !ch[z][1]) {
            x = ch[z][!ch[z][0]];
            transplant(z, x);
        } else {
            x = ch[y][1];
            if (par[y] == z) {
                par[x] = y;
            } else {
                transplant(y, x);
                ch[y][1] = ch[z][1];
                par[ch[y][1]] = y;
            }
            transplant(z, y);
            ch[y][0] = ch[z][0];
            par[ch[y][0]] = y;
            red[y] = red[z];
            sz[y] = sz[z];
        }
        if (!black) return;
        while (x != root && !red[x]) {
            int p = par[x], d = ch[p][0] != x, w = ch[p][!d];
            if (red[w]) {
                red[w] = false;
                red[p] = true;
                rotate(p, d);
                w = ch[p][!d];
            }
            if (!red[ch[w][0]] && !red[ch[w][1]]) {
                red[w] = true;
                x = p;
            } else {
                if (!red[ch[w][!d]]) {
                    red[ch[w][d]] = false;
                    red[w] = true;
                    rotate(w, !d);
                    w = ch[p][!d];
                }
                red[w] = red[p];
                red[p] = false;
                red[ch[w][!d]] = false;
                rotate(p, d);
                x = root;
            }
        }
        red[x] = false;
    }
};

int main() {
    std::ios::sync_with_stdio(false);
    Tree t;
    int q = 0;
    std::string op;
    long long v = 0;
    for (std::cin >> q; q-- > 0 && std::cin >> op;) {
        if (op != "dump") std::cin >> v;
        if (op == "insert") {
            t.insert(v);
        } else if (op == "delete") {
            t.erase(v);
        } else if (op == "rank") {
            long long r = 0;
            for (int x = t.root; x;) {
                if (t.key[x] < v) {
                    r += t.sz[t.ch[x][0]] + 1;
                    x = t.ch[x][1];
                } else {
                    x = t.ch[x][0];
                }
            }
            std::cout << r << '\n';
        } else if (op == "select") {
            if (v > t.sz[t.root]) {
                std::cout << "none\n";
                continue;
            }
            int x = t.root;
            while (v != t.sz[t.ch[x][0]] + 1) {
                if (v <= t.sz[t.ch[x][0]]) {
                    x = t.ch[x][0];
                } else {
                    v -= t.sz[t.ch[x][0]] + 1;
                    x = t.ch[x][1];
                }
            }
            std::cout << t.key[x] << '\n';
        } else {
            std::cout << "tree:";
            std::vector<int> st;
            if (t.root) st.push_back(t.root);
            while (!st.empty()) {
                int x = st.back();
                st.pop_back();
                std::cout << ' ' << t.key[x] << (t.red[x] ? 'R' : 'B');
                if (t.ch[x][1]) st.push_back(t.ch[x][1]);
                if (t.ch[x][0]) st.push_back(t.ch[x][0]);
            }
            std::cout << '\n';
        }
    }
}
