#include <cstdint>
#include <cstdio>
#include <deque>
#include <iostream>
#include <string>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::size_t n = 0;
    int64_t q = 0;
    std::cin >> n >> q;
    std::vector<int64_t> arrive(n), rem(n);
    for (std::size_t i = 0; i < n; i++) std::cin >> arrive[i] >> rem[i];

    std::deque<std::size_t> queue;
    std::string out;
    std::size_t nxt = 0, done = 0;
    int64_t t = 0;
    while (done < n) {
        while (nxt < n && arrive[nxt] <= t) queue.push_back(nxt++);
        if (queue.empty()) {
            t = arrive[nxt];
            continue;
        }
        std::size_t j = queue.front();
        queue.pop_front();
        int64_t r = std::min(q, rem[j]);
        t += r;
        rem[j] -= r;
        while (nxt < n && arrive[nxt] <= t) queue.push_back(nxt++);
        if (rem[j] > 0) {
            queue.push_back(j);
        } else {
            done++;
            out += std::to_string(j + 1);
            out += ' ';
            out += std::to_string(t);
            out += '\n';
        }
    }
    std::cout << out;
}
