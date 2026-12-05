#include <iostream>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    size_t r = 0, c = 0;
    long long k = 0;
    std::cin >> r >> c >> k;
    std::vector<std::vector<long long>> m(r, std::vector<long long>(c));
    for (auto &row : m)
        for (auto &x : row) std::cin >> x;
    for (long long t = 0; t < k % 4; t++) {
        std::vector<std::vector<long long>> rot(m[0].size(), std::vector<long long>(m.size()));
        for (size_t i = 0; i < m.size(); i++)
            for (size_t j = 0; j < m[0].size(); j++) rot[j][m.size() - 1 - i] = m[i][j];
        m.swap(rot);
    }
    for (auto &row : m)
        for (size_t j = 0; j < row.size(); j++) std::cout << row[j] << (j + 1 < row.size() ? ' ' : '\n');
    std::vector<long long> s;
    long long top = 0, bot = static_cast<long long>(m.size()) - 1, lef = 0, rig = static_cast<long long>(m[0].size()) - 1;
    auto at = [&](long long i, long long j) { return m[static_cast<size_t>(i)][static_cast<size_t>(j)]; };
    while (top <= bot && lef <= rig) {
        for (long long j = lef; j <= rig; j++) s.push_back(at(top, j));
        for (long long i = top + 1; i <= bot; i++) s.push_back(at(i, rig));
        for (long long j = rig - 1; top < bot && j >= lef; j--) s.push_back(at(bot, j));
        for (long long i = bot - 1; lef < rig && i > top; i--) s.push_back(at(i, lef));
        top++, bot--, lef++, rig--;
    }
    for (size_t i = 0; i < s.size(); i++) std::cout << s[i] << (i + 1 < s.size() ? ' ' : '\n');
}
