#include <algorithm>
#include <iostream>
#include <string>

int main() {
    std::ios::sync_with_stdio(false);
    std::string mode;
    std::cin >> mode;
    if (mode == "compress") {
        int w = 0, mx = 0;
        std::string s;
        std::cin >> w >> mx >> s;
        const int n = static_cast<int>(s.size());
        std::string out;
        int k = 0;
        for (int i = 0; i < n; k++) {
            const int cap = std::min(mx, n - 1 - i);
            int best = 0, off = 0;
            for (int j = i - 1; j >= std::max(0, i - w) && best < cap; j--) {
                int l = 0;
                while (l < cap && s[j + l] == s[i + l]) l++;
                if (l > best) best = l, off = i - j;
            }
            out += std::to_string(off) + ' ' + std::to_string(best) + ' ' + s[i + best] + '\n';
            i += best + 1;
        }
        std::cout << k << '\n' << out;
    } else {
        int k = 0;
        std::cin >> k;
        std::string text;
        while (k-- > 0) {
            size_t off = 0, len = 0;
            char c = 0;
            std::cin >> off >> len >> c;
            while (len-- > 0) text += text[text.size() - off];
            text += c;
        }
        std::cout << text << '\n';
    }
}
