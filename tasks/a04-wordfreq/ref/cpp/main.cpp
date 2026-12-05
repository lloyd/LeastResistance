#include <algorithm>
#include <cctype>
#include <iostream>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

int main() {
    size_t k = 0;
    std::cin >> k;
    std::string text{std::istreambuf_iterator<char>(std::cin), {}}, w;
    std::unordered_map<std::string, int> counts;
    for (char c : text + ' ') {
        if (isalpha(static_cast<unsigned char>(c))) {
            w += static_cast<char>(tolower(static_cast<unsigned char>(c)));
        } else if (!w.empty()) {
            counts[w]++;
            w.clear();
        }
    }
    std::vector<std::pair<std::string, int>> v(counts.begin(), counts.end());
    std::sort(v.begin(), v.end(), [](auto &a, auto &b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    for (size_t i = 0; i < v.size() && i < k; i++) std::cout << v[i].first << ' ' << v[i].second << '\n';
}
