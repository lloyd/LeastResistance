#include <iostream>
#include <string>

int main() {
    int q = 0;
    std::string op, s;
    std::cin >> q;
    while (q-- > 0 && std::cin >> op >> s) {
        std::string out;
        for (size_t i = 0, j = 0; i < s.size(); i = j) {
            j = i;
            if (op == "E") {
                while (j < s.size() && s[j] == s[i]) j++;
                out += std::to_string(j - i) + s[i];
            } else {
                while (isdigit(static_cast<unsigned char>(s[j]))) j++;
                out.append(std::stoul(s.substr(i, j - i)), s[j]);
                j++;
            }
        }
        std::cout << out << '\n';
    }
}
