#include <algorithm>
#include <iostream>
#include <queue>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    int n = 0, m = 0, s = 0, t = 0;
    std::cin >> n >> m >> s >> t;
    std::vector<int> head(n + 1, -1), to, nxt, eu(m), ev(m);
    std::vector<long long> cap;
    auto add = [&](int a, int b, long long c) {
        to.push_back(b);
        cap.push_back(c);
        nxt.push_back(head[a]);
        head[a] = static_cast<int>(to.size()) - 1;
    };
    for (int i = 0; i < m; i++) {
        long long c = 0;
        std::cin >> eu[i] >> ev[i] >> c;
        add(eu[i], ev[i], c);
        add(ev[i], eu[i], 0);
    }
    std::vector<int> level(n + 1);
    auto levels = [&] {
        std::fill(level.begin(), level.end(), -1);
        level[s] = 0;
        std::queue<int> q;
        q.push(s);
        while (!q.empty()) {
            int u = q.front();
            q.pop();
            for (int e = head[u]; e != -1; e = nxt[e])
                if (cap[e] && level[to[e]] < 0) {
                    level[to[e]] = level[u] + 1;
                    q.push(to[e]);
                }
        }
        return level[t] >= 0;
    };
    long long flow = 0;
    std::vector<int> path;
    while (levels()) {
        std::vector<int> it = head;
        for (;;) {
            path.clear();
            int u = s;
            while (u != t) {
                int e = it[u];
                while (e != -1 && !(cap[e] && level[to[e]] == level[u] + 1)) e = nxt[e];
                it[u] = e;
                if (e != -1) {
                    path.push_back(e);
                    u = to[e];
                } else if (!path.empty()) {
                    // A dead end can never reach the sink in this phase.
                    level[u] = -1;
                    u = to[path.back() ^ 1];
                    path.pop_back();
                } else {
                    break;
                }
            }
            if (u != t) break;
            long long f = cap[path[0]];
            for (int e : path) f = std::min(f, cap[e]);
            for (int e : path) {
                cap[e] -= f;
                cap[e ^ 1] += f;
            }
            flow += f;
        }
    }
    std::cout << "flow " << flow << "\nside";
    for (int v = 1; v <= n; v++)
        if (level[v] >= 0) std::cout << ' ' << v;
    std::cout << "\ncut";
    for (int i = 0; i < m; i++)
        if (level[eu[i]] >= 0 && level[ev[i]] < 0) std::cout << ' ' << i + 1;
    std::cout << '\n';
}
