#include <algorithm>
#include <cstdio>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    std::string mode, text;
    std::getline(std::cin, mode);
    std::vector<int> sym;
    std::vector<long long> weight;
    if (mode == "encode") {
        std::getline(std::cin, text);
        std::map<int, long long> count;
        for (unsigned char c : text) count[c]++;
        for (auto [b, f] : count) sym.push_back(b), weight.push_back(f);
    } else {
        int m = 0;
        std::cin >> m;
        sym.resize(m);
        weight.resize(m);
        for (int i = 0; i < m; i++) std::cin >> sym[i] >> weight[i];
    }
    const int m = static_cast<int>(sym.size());
    std::vector<std::pair<int, int>> kids;
    std::vector<int> live;
    for (int i = 0; i < m; i++) live.push_back(i);
    auto take_min = [&] {
        auto it = std::min_element(live.begin(), live.end(), [&](int a, int b) {
            return std::pair(weight[a], a) < std::pair(weight[b], b);
        });
        int id = *it;
        live.erase(it);
        return id;
    };
    while (live.size() > 1) {
        int x = take_min();
        int y = take_min();
        kids.emplace_back(x, y);
        weight.push_back(weight[x] + weight[y]);
        live.push_back(static_cast<int>(weight.size()) - 1);
    }
    const int root = static_cast<int>(weight.size()) - 1;
    std::vector<std::string> code(weight.size(), m == 1 ? "0" : "");
    for (int node = root; node >= m; node--) {
        auto [x, y] = kids[node - m];
        code[x] = code[node] + "0";
        code[y] = code[node] + "1";
    }

    if (mode == "encode") {
        std::vector<int> index(128);
        std::cout << m << '\n';
        for (int i = 0; i < m; i++) {
            std::cout << sym[i] << ' ' << weight[i] << ' ' << code[i] << '\n';
            index[sym[i]] = i;
        }
        std::string bits;
        for (unsigned char c : text) bits += code[index[c]];
        std::cout << bits.size() << '\n';
        bits.resize((bits.size() + 7) / 8 * 8, '0');
        std::string hex;
        char buf[3];
        for (size_t i = 0; i < bits.size(); i += 8) {
            std::snprintf(buf, sizeof buf, "%02x", std::stoi(bits.substr(i, 8), nullptr, 2));
            hex += buf;
        }
        std::cout << hex << '\n';
    } else {
        long long nbits = 0;
        std::string hex, out;
        std::cin >> nbits >> hex;
        int node = root;
        for (long long i = 0; i < nbits; i++) {
            const char h = hex[i / 4];
            int bit = ((h <= '9' ? h - '0' : h - 'a' + 10) >> (3 - i % 4)) & 1;
            if (m > 1) node = bit ? kids[node - m].second : kids[node - m].first;
            if (node < m) out += static_cast<char>(sym[node]), node = root;
        }
        std::cout << out << '\n';
    }
}
