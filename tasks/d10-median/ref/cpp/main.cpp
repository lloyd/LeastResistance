#include <functional>
#include <iostream>
#include <queue>
#include <string>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::size_t q = 0;
    std::cin >> q;
    // A sorted vector would shift up to half a million entries on every add;
    // two heaps make each command O(log n). low holds the smaller ceil(m/2)
    // values, so its top is the median.
    std::priority_queue<int> low;
    std::priority_queue<int, std::vector<int>, std::greater<>> high;
    std::string t, out;
    for (std::size_t k = 0; k < q; k++) {
        std::cin >> t;
        if (t == "?") {
            out += std::to_string(low.top());
            out += '\n';
            continue;
        }
        if (t == "-") {
            low.pop();
        } else {
            int x = std::stoi(t);
            if (!low.empty() && x > low.top()) high.push(x);
            else low.push(x);
        }
        if (low.size() > high.size() + 1) {
            high.push(low.top());
            low.pop();
        } else if (low.size() < high.size()) {
            low.push(high.top());
            high.pop();
        }
    }
    std::cout << out;
}
