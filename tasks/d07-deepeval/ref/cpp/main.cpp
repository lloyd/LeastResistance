#include <cstdint>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {

constexpr int64_t M = 1000003;

struct Frame {
    char op;
    int64_t acc;
    int64_t count;
};

int64_t fold(char op, int64_t acc, int64_t v) {
    switch (op) {
    case '+': return (acc + v) % M;
    case '*': return acc * v % M;
    case '-': return ((acc - v) % M + M) % M;
    case 'a': return acc > v ? acc : v;
    default: return acc < v ? acc : v;
    }
}

// Nesting reaches hundreds of thousands of levels, more than the stack holds
// as recursion (and far more under AddressSanitizer), so open expressions
// live on a vector.
int64_t evaluate(const std::string& s, std::size_t i, std::size_t e, std::vector<Frame>& stack) {
    stack.clear();
    int64_t result = 0;
    while (i < e) {
        char c = s[i];
        if (c == ' ') {
            i++;
            continue;
        }
        if (c == '(') {
            char op = s[i + 1];
            if (op == 'm') {
                op = s[i + 2];
                i += 4;
            } else {
                i += 2;
            }
            stack.push_back({op, 0, 0});
            continue;
        }
        int64_t v = 0;
        while (i < e && s[i] >= '0' && s[i] <= '9') v = v * 10 + (s[i++] - '0');
        for (;;) {
            if (stack.empty()) {
                result = v;
                break;
            }
            Frame& top = stack.back();
            top.acc = top.count == 0 ? v : fold(top.op, top.acc, v);
            top.count++;
            if (i >= e || s[i] != ')') break;
            i++;
            v = top.op == '-' && top.count == 1 ? (M - top.acc) % M : top.acc;
            stack.pop_back();
        }
    }
    return result;
}

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::string s(std::istreambuf_iterator<char>(std::cin), {});
    std::size_t nl = s.find('\n');
    long t = std::stol(s.substr(0, nl));
    std::size_t pos = nl + 1;
    std::vector<Frame> stack;
    std::string out;
    for (long k = 0; k < t; k++) {
        std::size_t end = s.find('\n', pos);
        out += std::to_string(evaluate(s, pos, end, stack));
        out += '\n';
        pos = end + 1;
    }
    std::cout << out;
}
