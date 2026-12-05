#include <algorithm>
#include <iostream>
#include <string>

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::string line;
    std::getline(std::cin, line);
    long q = std::stol(line);

    // Splicing one string copies the whole text on every edit; two stacks that
    // meet at the cursor make every edit cost only the characters it touches.
    // The text after the cursor is kept reversed, its first character last.
    std::string left, right, out;
    for (long n = 0; n < q; n++) {
        std::getline(std::cin, line);
        char cmd = line[0];
        if (cmd == 'i') {
            left.append(line, 2, std::string::npos);
            continue;
        }
        std::size_t k = std::stoul(line.substr(2));
        if (cmd == 'l') {
            k = std::min(k, left.size());
            right.append(left.rbegin(), left.rbegin() + static_cast<long>(k));
            left.resize(left.size() - k);
        } else if (cmd == 'r') {
            k = std::min(k, right.size());
            left.append(right.rbegin(), right.rbegin() + static_cast<long>(k));
            right.resize(right.size() - k);
        } else if (cmd == 'b') {
            left.resize(left.size() - std::min(k, left.size()));
        } else if (cmd == 'd') {
            right.resize(right.size() - std::min(k, right.size()));
        } else {
            k = std::min(k, right.size());
            out.append(right.rbegin(), right.rbegin() + static_cast<long>(k));
            out += '\n';
        }
    }
    out += left;
    out.append(right.rbegin(), right.rend());
    out += '\n';
    std::cout << out;
}
