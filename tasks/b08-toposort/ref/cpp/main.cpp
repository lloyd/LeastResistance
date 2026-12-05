#include <algorithm>
#include <functional>
#include <iostream>
#include <queue>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    int n = 0, m = 0;
    std::cin >> n >> m;
    std::vector<std::vector<int>> succ(n + 1), pred(n + 1);
    std::vector<int> deg(n + 1);
    for (int i = 0; i < m; i++) {
        int u = 0, v = 0;
        std::cin >> u >> v;
        succ[u].push_back(v);
        pred[v].push_back(u);
        deg[v]++;
    }
    std::priority_queue<int, std::vector<int>, std::greater<>> heap;
    for (int v = 1; v <= n; v++)
        if (deg[v] == 0) heap.push(v);
    std::vector<int> order;
    while (!heap.empty()) {
        int u = heap.top();
        heap.pop();
        order.push_back(u);
        for (int v : succ[u])
            if (--deg[v] == 0) heap.push(v);
    }
    if (static_cast<int>(order.size()) == n) {
        std::cout << "order";
        for (int v : order) std::cout << ' ' << v;
        std::cout << '\n';
        return 0;
    }
    // A vertex was removed exactly when its in-degree reached zero.
    int x = 1;
    while (deg[x] == 0) x++;
    std::vector<int> pos(n + 1, -1), walk;
    while (pos[x] < 0) {
        pos[x] = static_cast<int>(walk.size());
        walk.push_back(x);
        int best = 0;
        for (int p : pred[x])
            if (deg[p] && (!best || p < best)) best = p;
        x = best;
    }
    std::vector<int> cyc(walk.begin() + pos[x], walk.end());
    std::reverse(cyc.begin(), cyc.end());
    std::rotate(cyc.begin(), std::min_element(cyc.begin(), cyc.end()), cyc.end());
    std::cout << "cycle";
    for (int v : cyc) std::cout << ' ' << v;
    std::cout << '\n';
}
