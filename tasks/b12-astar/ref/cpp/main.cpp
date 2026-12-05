#include <algorithm>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <queue>
#include <string>
#include <tuple>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    int rows = 0, cols = 0;
    std::cin >> rows >> cols;
    std::string grid;
    for (int r = 0; r < rows; r++) {
        std::string line;
        std::cin >> line;
        grid += line;
    }
    const int cells = rows * cols, start = static_cast<int>(grid.find('S')), goal = static_cast<int>(grid.find('G'));
    auto h = [&](int x) { return std::abs(x / cols - goal / cols) + std::abs(x % cols - goal % cols); };
    const int INF = 1 << 30;
    std::vector<int> g(cells, INF), parent(cells, -1);
    std::vector<bool> closed(cells);
    using Key = std::tuple<int, int, int>;
    std::priority_queue<Key, std::vector<Key>, std::greater<>> open;
    g[start] = 0;
    open.emplace(h(start), h(start), start);
    int expanded = 0;
    while (!open.empty()) {
        auto [f, hx, x] = open.top();
        open.pop();
        if (closed[x] || f - hx != g[x]) continue;
        closed[x] = true;
        expanded++;
        if (x == goal) break;
        int r = x / cols, c = x % cols;
        for (int y : {r > 0 ? x - cols : -1, r + 1 < rows ? x + cols : -1, c > 0 ? x - 1 : -1, c + 1 < cols ? x + 1 : -1}) {
            if (y < 0 || grid[y] == '#' || closed[y]) continue;
            int ng = g[x] + (grid[y] >= '1' && grid[y] <= '9' ? grid[y] - '0' : 1);
            if (ng < g[y]) {
                g[y] = ng;
                parent[y] = x;
                open.emplace(ng + h(y), h(y), y);
            }
        }
    }
    if (!closed[goal]) {
        std::cout << "unreachable\nexpanded " << expanded << '\n';
        return 0;
    }
    std::string path;
    for (int y = goal; y != start; y = parent[y]) {
        int d = y - parent[y];
        path += d == -cols ? 'U' : d == cols ? 'D' : d == -1 ? 'L' : 'R';
    }
    std::reverse(path.begin(), path.end());
    std::cout << "cost " << g[goal] << "\nexpanded " << expanded << "\npath " << path << '\n';
}
