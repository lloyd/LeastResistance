#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

namespace {

// std::from_chars rejects a leading '+' and leaves the value unset on overflow; strtod does neither.
double parse(const std::string &s) { return std::strtod(s.c_str(), nullptr); }

std::string chars(double x, std::chars_format f, int precision = -1) {
    char buf[512];
    auto r = precision < 0 ? std::to_chars(buf, buf + sizeof buf, x, f)
                           : std::to_chars(buf, buf + sizeof buf, x, f, precision);
    return std::string(buf, r.ptr);
}

std::string short_text(double x) {
    if (std::isinf(x)) return x < 0 ? "-inf" : "inf";
    std::string sign = std::signbit(x) ? "-" : "";
    if (x == 0) return sign + "0";
    // Shortest round-trip digits, nearest and ties to even, as d.ddde<p>.
    std::string s = chars(std::fabs(x), std::chars_format::scientific);
    size_t e = s.find('e');
    std::string d = s.substr(0, e);
    if (d.size() > 1) d.erase(1, 1);
    int p = std::stoi(s.substr(e + 1));
    int n = static_cast<int>(d.size());
    if (p < -5 || p > 14)
        return sign + d.substr(0, 1) + (n > 1 ? "." + d.substr(1) : "") + "e" + (p < 0 ? "-" : "+") +
               std::to_string(std::abs(p));
    if (p >= n - 1) return sign + d + std::string(p - n + 1, '0');
    if (p >= 0) return sign + d.substr(0, p + 1) + "." + d.substr(p + 1);
    return sign + "0." + std::string(-p - 1, '0') + d;
}

std::string run(const std::string &line) {
    std::istringstream in(line);
    std::string op, a, b;
    in >> op >> a >> b;
    double x = parse(a);
    if (op == "short") return short_text(x);
    if (op == "fix" || op == "sci") {
        if (std::isinf(x)) return x < 0 ? "-inf" : "inf";
        char buf[512];
        std::snprintf(buf, sizeof buf, op == "fix" ? "%.*f" : "%.*e", std::stoi(b), x);
        return buf;
    }
    if (op == "bits") {
        std::uint64_t u;
        std::memcpy(&u, &x, sizeof u);
        char buf[20];
        std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(u));
        return buf;
    }
    if (op == "next") return short_text(std::nextafter(x, INFINITY));
    if (op == "add") return short_text(x + parse(b));
    return short_text(x * parse(b));
}

}  // namespace

int main() {
    try {
        std::ios::sync_with_stdio(false);
        std::string line, out;
        std::getline(std::cin, line);
        int n = std::stoi(line);
        for (int i = 0; i < n && std::getline(std::cin, line); i++) out += run(line) + "\n";
        std::cout << out;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
