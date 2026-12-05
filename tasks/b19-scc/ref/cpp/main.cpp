#include <functional>
#include <iostream>
#include <queue>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    int n = 0, m = 0;
    std::cin >> n >> m;
    std::vector<std::vector<int>> adj(n + 1);
    for (int i = 0; i < m; i++) {
        int u = 0, v = 0;
        std::cin >> u >> v;
        adj[u].push_back(v);
    }
    // Iterative Tarjan: a long path would overflow the call stack.
    std::vector<int> idx(n + 1), low(n + 1), comp(n + 1), it(n + 1), stk, cs;
    std::vector<bool> onstk(n + 1);
    int counter = 0, k = 0;
    auto visit = [&](int v) {
        idx[v] = low[v] = ++counter;
        stk.push_back(v);
        onstk[v] = true;
        cs.push_back(v);
    };
    for (int root = 1; root <= n; root++) {
        if (idx[root]) continue;
        visit(root);
        while (!cs.empty()) {
            int v = cs.back();
            if (it[v] < static_cast<int>(adj[v].size())) {
                int w = adj[v][it[v]++];
                if (!idx[w]) visit(w);
                else if (onstk[w]) low[v] = std::min(low[v], idx[w]);
                continue;
            }
            cs.pop_back();
            if (!cs.empty()) low[cs.back()] = std::min(low[cs.back()], low[v]);
            if (low[v] == idx[v]) {
                k++;
                int w = 0;
                do {
                    w = stk.back();
                    stk.pop_back();
                    onstk[w] = false;
                    comp[w] = k;
                } while (w != v);
            }
        }
    }
    std::vector<std::vector<int>> members(k + 1), cadj(k + 1);
    for (int v = 1; v <= n; v++) members[comp[v]].push_back(v);
    std::vector<int> stamp(k + 1), deg(k + 1);
    int e = 0;
    for (int a = 1; a <= k; a++)
        for (int u : members[a])
            for (int v : adj[u]) {
                int b = comp[v];
                if (b != a && stamp[b] != a) {
                    stamp[b] = a;
                    cadj[a].push_back(b);
                    deg[b]++;
                    e++;
                }
            }
    std::cout << k << ' ' << e << '\n';
    std::priority_queue<int, std::vector<int>, std::greater<>> heap;
    for (int a = 1; a <= k; a++)
        if (!deg[a]) heap.push(members[a][0]);
    while (!heap.empty()) {
        int a = comp[heap.top()];
        heap.pop();
        for (size_t j = 0; j < members[a].size(); j++) std::cout << (j ? " " : "") << members[a][j];
        std::cout << '\n';
        for (int b : cadj[a])
            if (--deg[b] == 0) heap.push(members[b][0]);
    }
}
