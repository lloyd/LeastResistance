#include <algorithm>
#include <cctype>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>

struct SyntaxFail {
    std::string msg;
};

// Evaluates while parsing: post-order evaluation is the order in which the
// recursive descent finishes each node. The first evaluation error is kept,
// but parsing goes on because a later syntax error wins over it.
struct Calc {
    std::string_view s;
    size_t i = 0, col = 0;
    std::string_view tok;
    std::string err;

    static bool digit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }

    void advance() {
        while (i < s.size() && s[i] == ' ') i++;
        size_t j = std::min(i + 1, s.size());
        if (i < s.size() && digit(s[i]))
            while (j < s.size() && digit(s[j])) j++;
        col = i + 1;
        tok = s.substr(i, j - i);
        i = j;
    }

    bool at(std::string_view ops) const { return tok.size() == 1 && ops.find(tok[0]) != std::string_view::npos; }

    [[noreturn]] void unexpected() const {
        std::string what = tok.empty() ? "end of input" : "'" + std::string(tok) + "'";
        throw SyntaxFail{"error at " + std::to_string(col) + ": unexpected " + what};
    }

    int64_t bad(size_t c, const std::string &msg) {
        if (err.empty()) err = "error at " + std::to_string(c) + ": " + msg;
        return 0;
    }

    int64_t overflow(size_t c) { return bad(c, "overflow"); }

    int64_t expr() {
        int64_t a = term(), r = 0;
        while (at("+-")) {
            char op = tok[0];
            size_t c = col;
            advance();
            int64_t b = term();
            bool over = op == '+' ? __builtin_add_overflow(a, b, &r) : __builtin_sub_overflow(a, b, &r);
            a = over ? overflow(c) : r;
        }
        return a;
    }

    int64_t term() {
        constexpr int64_t lo = std::numeric_limits<int64_t>::min();
        int64_t a = unary(), r = 0;
        while (at("*/%")) {
            char op = tok[0];
            size_t c = col;
            advance();
            int64_t b = unary();
            if (op == '*')
                a = __builtin_mul_overflow(a, b, &r) ? overflow(c) : r;
            else if (b == 0)
                a = bad(c, "division by zero");
            else if (op == '/')
                a = a == lo && b == -1 ? overflow(c) : a / b;
            else
                a = b == -1 ? 0 : a % b;
        }
        return a;
    }

    int64_t unary() {
        if (at("-")) {
            size_t c = col;
            advance();
            int64_t a = unary();
            return a == std::numeric_limits<int64_t>::min() ? overflow(c) : -a;
        }
        int64_t a = primary();
        if (!at("^")) return a;
        size_t c = col;
        advance();
        int64_t b = unary();
        if (b < 0) return bad(c, "negative exponent");
        if (b >= 64) {
            if (a < -1 || a > 1) return overflow(c);
            b = 62 + b % 2;
        }
        int64_t r = 1;
        for (; b > 0; b--)
            if (__builtin_mul_overflow(r, a, &r)) return overflow(c);
        return r;
    }

    int64_t primary() {
        if (!tok.empty() && digit(tok[0])) {
            int64_t v = 0;
            for (char ch : tok) {
                int d = ch - '0';
                if (v > (std::numeric_limits<int64_t>::max() - d) / 10)
                    throw SyntaxFail{"error at " + std::to_string(col) + ": number too large"};
                v = v * 10 + d;
            }
            advance();
            return v;
        }
        if (!at("(")) unexpected();
        advance();
        int64_t v = expr();
        if (!at(")")) unexpected();
        advance();
        return v;
    }
};

static std::string evaluate(std::string_view s) {
    Calc c;
    c.s = s;
    try {
        c.advance();
        int64_t v = c.expr();
        if (!c.tok.empty()) c.unexpected();
        return c.err.empty() ? std::to_string(v) : c.err;
    } catch (const SyntaxFail &e) {
        return e.msg;
    }
}

int main() {
    std::ios::sync_with_stdio(false);
    std::string line;
    std::getline(std::cin, line);
    int n = std::stoi(line);
    std::string out;
    while (n-- > 0) {
        if (!std::getline(std::cin, line)) line.clear();
        out += evaluate(line) + '\n';
    }
    std::cout << out;
}
