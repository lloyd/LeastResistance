#include <algorithm>
#include <cstdio>
#include <exception>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

bool is_cont(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

// Splits UTF-8 into code points, each kept as its bytes.
std::vector<std::string_view> code_points(std::string_view s) {
    std::vector<std::string_view> out;
    for (size_t i = 0; i < s.size();) {
        size_t j = i + 1;
        while (j < s.size() && is_cont(s[j])) j++;
        out.push_back(s.substr(i, j - i));
        i = j;
    }
    return out;
}

unsigned long decode(std::string_view cp) {
    auto b0 = static_cast<unsigned char>(cp[0]);
    if (cp.size() == 1) return b0;
    unsigned long v = b0 & (0x3F >> (cp.size() - 1));
    for (size_t k = 1; k < cp.size(); k++) v = (v << 6) | (static_cast<unsigned char>(cp[k]) & 0x3F);
    return v;
}

std::string join(const std::vector<std::string_view> &cps, size_t from, size_t to) {
    std::string r;
    for (size_t i = from; i < to; i++) r += cps[i];
    return r;
}

std::string run(std::string_view cmd) {
    size_t tab = cmd.find('\t');
    std::string_view text = cmd.substr(tab + 1);
    std::istringstream head{std::string(cmd.substr(0, tab))};
    std::string op;
    size_t a = 0, b = 0;
    head >> op >> a >> b;
    auto cps = code_points(text);
    if (op == "len") {
        size_t wide = 0;
        for (auto cp : cps) wide += cp.size() == 4;
        return std::to_string(text.size()) + " " + std::to_string(cps.size()) + " " + std::to_string(cps.size() + wide);
    }
    if (op == "rev") {
        std::string r;
        for (auto it = cps.rbegin(); it != cps.rend(); ++it) r += *it;
        return r;
    }
    if (op == "upper" || op == "lower") {
        // std::toupper depends on the locale; only the ASCII letters may change.
        std::string r(text);
        for (char &c : r) {
            if (op == "upper" && c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
            if (op == "lower" && c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        }
        return r;
    }
    if (op == "sub") {
        size_t from = std::min(a, cps.size());
        return join(cps, from, std::min(cps.size(), from + b));
    }
    if (op == "trunc") {
        size_t end = std::min(a, text.size());
        while (end < text.size() && end > 0 && is_cont(text[end])) end--;
        return std::string(text.substr(0, end));
    }
    if (op == "at") {
        if (a >= cps.size()) return "none";
        char buf[16];
        std::snprintf(buf, sizeof buf, "U+%04lX", decode(cps[a]));
        return buf;
    }
    if (op == "pad") return std::string(a > cps.size() ? a - cps.size() : 0, '.') + std::string(text);
    size_t sep = text.find('\t');
    std::string_view hay = text.substr(sep + 1);
    size_t at = hay.find(text.substr(0, sep));
    return at == std::string_view::npos ? "-1" : std::to_string(code_points(hay.substr(0, at)).size());
}

}  // namespace

int main() {
    try {
        std::string in{std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>()};
        std::string_view rest = in;
        size_t nl = rest.find('\n');
        long n = std::stol(std::string(rest.substr(0, nl)));
        rest.remove_prefix(nl + 1);
        std::string out;
        for (long i = 0; i < n; i++) {
            nl = rest.find('\n');
            out += run(rest.substr(0, nl));
            out += '\n';
            rest.remove_prefix(nl == std::string_view::npos ? rest.size() : nl + 1);
        }
        std::cout.write(out.data(), static_cast<std::streamsize>(out.size()));
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
