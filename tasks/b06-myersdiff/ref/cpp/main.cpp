#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

static std::vector<std::string> read_seq() {
    size_t n = 0;
    std::cin >> n;
    std::vector<std::string> seq(n);
    for (auto &s : seq) std::cin >> s;
    return seq;
}

int main() {
    std::ios::sync_with_stdio(false);
    const auto a = read_seq(), b = read_seq();
    const int n = static_cast<int>(a.size()), m = static_cast<int>(b.size());
    // V is stored shifted by off, so diagonal k lives at index k + off.
    const int off = std::min(n + m, 1000) + 1;
    std::vector<int> v(2 * off + 1);
    std::vector<std::vector<int>> trace;
    for (bool done = false; !done;) {
        const int d = static_cast<int>(trace.size());
        trace.push_back(v);
        for (int k = -d; k <= d && !done; k += 2) {
            int x = k == -d || (k != d && v[off + k - 1] < v[off + k + 1]) ? v[off + k + 1] : v[off + k - 1] + 1;
            int y = x - k;
            while (x < n && y < m && a[x] == b[y]) x++, y++;
            v[off + k] = x;
            done = x >= n && y >= m;
        }
    }
    std::vector<std::string> script;
    int x = n, y = m;
    for (int d = static_cast<int>(trace.size()) - 1; d > 0; d--) {
        const auto &t = trace[d];
        const int k = x - y;
        const bool down = k == -d || (k != d && t[off + k - 1] < t[off + k + 1]);
        const int pk = down ? k + 1 : k - 1, px = t[off + pk], py = px - pk;
        while (x > (down ? px : px + 1)) script.push_back("= " + a[--x]);
        script.push_back(down ? "+ " + b[py] : "- " + a[px]);
        x = px, y = py;
    }
    while (x > 0) script.push_back("= " + a[--x]);
    std::cout << trace.size() - 1 << '\n';
    std::for_each(script.rbegin(), script.rend(), [](const std::string &s) { std::cout << s << '\n'; });
}
