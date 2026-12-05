#include <functional>
#include <iostream>
#include <queue>
#include <utility>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    const long long MOD = 1000000007, INF = 1LL << 62;
    int n = 0, m = 0, s = 0;
    std::cin >> n >> m >> s;
    std::vector<std::vector<std::pair<int, int>>> adj(n + 1);
    for (int i = 0; i < m; i++) {
        int u = 0, v = 0, w = 0;
        std::cin >> u >> v >> w;
        adj[u].emplace_back(v, w);
    }
    std::vector<long long> dist(n + 1, INF), ways(n + 1);
    dist[s] = 0;
    ways[s] = 1;
    using Item = std::pair<long long, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> heap;
    heap.emplace(0, s);
    while (!heap.empty()) {
        auto [d, u] = heap.top();
        heap.pop();
        if (d > dist[u]) continue;
        for (auto [v, w] : adj[u]) {
            if (d + w < dist[v]) {
                dist[v] = d + w;
                ways[v] = ways[u];
                heap.emplace(dist[v], v);
            } else if (d + w == dist[v]) {
                ways[v] = (ways[v] + ways[u]) % MOD;
            }
        }
    }
    std::vector<int> pred(n + 1);
    for (int u = n; u >= 1; u--)
        for (auto [v, w] : adj[u])
            if (dist[u] + w == dist[v]) pred[v] = u;
    int q = 0;
    std::cin >> q;
    std::vector<int> path;
    while (q--) {
        int x = 0;
        std::cin >> x;
        if (dist[x] == INF) {
            std::cout << "unreachable\n";
            continue;
        }
        path.clear();
        for (int y = x; y != s; y = pred[y]) path.push_back(y);
        std::cout << dist[x] << ' ' << ways[x] << ' ' << s;
        for (auto it = path.rbegin(); it != path.rend(); ++it) std::cout << ' ' << *it;
        std::cout << '\n';
    }
}
