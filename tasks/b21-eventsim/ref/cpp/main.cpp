#include <cstdint>
#include <iostream>
#include <numeric>
#include <queue>
#include <tuple>
#include <vector>

struct Event {
    int64_t time, seq;
    int cust, server;
    bool operator>(const Event& o) const { return std::tie(time, seq) > std::tie(o.time, o.seq); }
};

static std::string frac(int64_t a, int64_t b) {
    int64_t g = std::gcd(a, b);
    return std::to_string(a / g) + "/" + std::to_string(b / g);
}

int main() {
    int n = 0, c = 0, k = 0;
    int64_t amax = 0, smax = 0;
    uint64_t state = 0;
    std::cin >> n >> c >> k >> amax >> smax >> state;
    auto next = [&state] {
        state += 0x9E3779B97F4A7C15ULL;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    };
    std::vector<int64_t> arr(n + 2), svc(n + 2), busy(c + 1);
    for (int i = 1; i <= n; i++) {
        arr[i] = arr[i - 1] + static_cast<int64_t>(next() % static_cast<uint64_t>(amax));
        svc[i] = 1 + static_cast<int64_t>(next() % static_cast<uint64_t>(smax));
    }
    std::priority_queue<Event, std::vector<Event>, std::greater<>> events;
    int64_t seq = 0, now = 0, wait_total = 0, wait_max = 0;
    std::vector<int> served(c + 1), idle(c + 1, 1), queue;
    size_t qhead = 0, qmax = 0;
    int rejected = 0;
    std::string out;
    auto log = [&](const char* what, int i, int s) {
        out += std::to_string(now) + " " + what + " " + std::to_string(i);
        if (s) out += " " + std::to_string(s);
        out += '\n';
    };
    auto start = [&](int i, int s) {
        log("start", i, s);
        idle[s] = 0;
        served[s]++;
        busy[s] += svc[i];
        wait_total += now - arr[i];
        wait_max = std::max(wait_max, now - arr[i]);
        events.push({now + svc[i], seq++, i, s});
    };
    events.push({arr[1], seq++, 1, 0});
    while (!events.empty()) {
        Event e = events.top();
        events.pop();
        now = e.time;
        if (e.server == 0) {
            log("arrive", e.cust, 0);
            if (e.cust < n) events.push({arr[e.cust + 1], seq++, e.cust + 1, 0});
            int s = 1;
            while (s <= c && !idle[s]) s++;
            if (s <= c) {
                start(e.cust, s);
            } else if (queue.size() - qhead < static_cast<size_t>(k)) {
                queue.push_back(e.cust);
                qmax = std::max(qmax, queue.size() - qhead);
                log("queue", e.cust, 0);
            } else {
                rejected++;
                log("reject", e.cust, 0);
            }
        } else {
            log("depart", e.cust, e.server);
            idle[e.server] = 1;
            if (qhead < queue.size()) start(queue[qhead++], e.server);
        }
    }
    int x = std::accumulate(served.begin(), served.end(), 0);
    std::cout << out << "served " << x << " rejected " << rejected << "\nwait total " << wait_total << " max "
              << wait_max << " mean " << frac(wait_total, x) << "\nqueue max " << qmax << "\nend " << now << '\n';
    for (int s = 1; s <= c; s++)
        std::cout << "server " << s << " served " << served[s] << " busy " << busy[s] << " utilization "
                  << frac(busy[s], now) << '\n';
}
