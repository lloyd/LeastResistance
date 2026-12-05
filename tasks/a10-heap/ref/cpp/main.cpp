#include <iostream>
#include <string>
#include <utility>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    int q = 0;
    std::string op;
    std::vector<long long> a;
    for (std::cin >> q; q-- > 0 && std::cin >> op;) {
        if (op == "push") {
            long long x = 0;
            std::cin >> x;
            a.push_back(x);
            for (size_t i = a.size() - 1; i > 0 && a[(i - 1) / 2] > a[i]; i = (i - 1) / 2) std::swap(a[i], a[(i - 1) / 2]);
        } else if ((op == "pop" || op == "peek") && a.empty()) {
            std::cout << "empty\n";
        } else if (op == "peek") {
            std::cout << a[0] << '\n';
        } else if (op == "pop") {
            std::cout << a[0] << '\n';
            a[0] = a.back();
            a.pop_back();
            for (size_t i = 0, c = 1; c < a.size(); i = c, c = 2 * i + 1) {
                if (c + 1 < a.size() && a[c + 1] < a[c]) c++;
                if (a[c] >= a[i]) break;
                std::swap(a[c], a[i]);
            }
        } else if (op == "size") {
            std::cout << a.size() << '\n';
        } else {
            std::cout << "heap:";
            for (long long x : a) std::cout << ' ' << x;
            std::cout << '\n';
        }
    }
}
