#include <cstdint>
#include <iostream>
#include <numeric>
#include <string>

struct Frac {
    int64_t n, d;
};

static int64_t floordiv(int64_t a, int64_t b) {
    int64_t q = a / b;
    return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
}

static Frac parse(const std::string& s) {
    size_t slash = s.find('/');
    int64_t n = std::stoll(s.substr(0, slash)), d = std::stoll(s.substr(slash + 1));
    int64_t g = std::gcd(n, d);
    return d < 0 ? Frac{-n / g, -d / g} : Frac{n / g, d / g};
}

static Frac add(Frac x, Frac y) {
    int64_t g = std::gcd(x.d, y.d);
    int64_t t = x.n * (y.d / g) + y.n * (x.d / g);
    int64_t h = std::gcd(t, g);
    return {t / h, x.d / g * (y.d / h)};
}

static Frac mul(Frac x, Frac y) {
    int64_t g1 = std::gcd(x.n, y.d), g2 = std::gcd(y.n, x.d);
    return {x.n / g1 * (y.n / g2), x.d / g2 * (y.d / g1)};
}

int main() {
    std::ios::sync_with_stdio(false);
    int q = 0;
    std::string op, s1, s2;
    for (std::cin >> q; q-- > 0 && std::cin >> op >> s1;) {
        Frac x = parse(s1);
        if (op == "floor") {
            std::cout << floordiv(x.n, x.d) << '\n';
            continue;
        }
        if (op == "cf") {
            for (int k = 0; x.d != 0; k++) {
                int64_t f = floordiv(x.n, x.d);
                std::cout << (k == 0 ? "[" : k == 1 ? "; " : ", ") << f;
                x = {x.d, x.n - f * x.d};
            }
            std::cout << "]\n";
            continue;
        }
        std::cin >> s2;
        Frac y = parse(s2), r{};
        if (op == "div") {
            if (y.n == 0) {
                std::cout << "division by zero\n";
                continue;
            }
            r = mul(x, y.n > 0 ? Frac{y.d, y.n} : Frac{-y.d, -y.n});
        } else if (op == "mul") {
            r = mul(x, y);
        } else {
            r = add(x, {op == "add" ? y.n : -y.n, y.d});
        }
        if (op == "cmp")
            std::cout << (r.n < 0 ? "<" : r.n > 0 ? ">" : "=") << '\n';
        else
            std::cout << r.n << '/' << r.d << '\n';
    }
}
