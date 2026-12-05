#include <bit>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <iostream>
#include <set>
#include <stdexcept>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using u64 = std::uint64_t;
using i64 = std::int64_t;

namespace {

// Signed overflow is undefined behaviour, so arithmetic stays on u64; since C++20
// the conversions between u64 and i64 are two's complement and always defined.
u64 tdiv(u64 a, u64 b) { return b == ~u64{0} ? 0 - a : static_cast<u64>(static_cast<i64>(a) / static_cast<i64>(b)); }
u64 tmod(u64 a, u64 b) { return b == ~u64{0} ? 0 : static_cast<u64>(static_cast<i64>(a) % static_cast<i64>(b)); }
u64 fdiv(u64 a, u64 b) {
    u64 q = tdiv(a, b);
    return tmod(a, b) != 0 && static_cast<i64>(a ^ b) < 0 ? q - 1 : q;
}
u64 mulhu(u64 a, u64 b) { return static_cast<u64>((static_cast<unsigned __int128>(a) * b) >> 64); }
i64 sv(u64 x) { return static_cast<i64>(x); }

template <typename F> u64 overflows(u64 a, u64 b, F f) {
    i64 r;
    return f(sv(a), sv(b), &r) ? 1 : 0;
}

const std::unordered_map<std::string, std::function<u64(u64, u64)>> OPS = {
    {"add", [](u64 a, u64 b) { return a + b; }},
    {"sub", [](u64 a, u64 b) { return a - b; }},
    {"mul", [](u64 a, u64 b) { return a * b; }},
    {"div", tdiv},
    {"mod", tmod},
    {"fdiv", fdiv},
    {"fmod", [](u64 a, u64 b) { return a - b * fdiv(a, b); }},
    {"udiv", [](u64 a, u64 b) { return a / b; }},
    {"umod", [](u64 a, u64 b) { return a % b; }},
    {"and", [](u64 a, u64 b) { return a & b; }},
    {"or", [](u64 a, u64 b) { return a | b; }},
    {"xor", [](u64 a, u64 b) { return a ^ b; }},
    {"shl", [](u64 a, u64 b) { return a << (b & 63); }},
    {"shr", [](u64 a, u64 b) { return a >> (b & 63); }},
    {"sar", [](u64 a, u64 b) { return static_cast<u64>(sv(a) >> (b & 63)); }},
    {"rotl", [](u64 a, u64 b) { return std::rotl(a, static_cast<int>(b & 63)); }},
    {"lt", [](u64 a, u64 b) { return u64{sv(a) < sv(b)}; }},
    {"ult", [](u64 a, u64 b) { return u64{a < b}; }},
    {"mulhu", mulhu},
    {"mulhs", [](u64 a, u64 b) { return mulhu(a, b) - (sv(a) < 0 ? b : 0) - (sv(b) < 0 ? a : 0); }},
    {"addv", [](u64 a, u64 b) { return overflows(a, b, [](i64 x, i64 y, i64 *r) { return __builtin_add_overflow(x, y, r); }); }},
    {"subv", [](u64 a, u64 b) { return overflows(a, b, [](i64 x, i64 y, i64 *r) { return __builtin_sub_overflow(x, y, r); }); }},
    {"mulv", [](u64 a, u64 b) { return overflows(a, b, [](i64 x, i64 y, i64 *r) { return __builtin_mul_overflow(x, y, r); }); }},
};
const std::set<std::string> DIVS = {"div", "mod", "fdiv", "fmod", "udiv", "umod"};

u64 literal(const std::string &tok) {
    if (tok.rfind("0x", 0) == 0) return std::stoull(tok.substr(2), nullptr, 16);
    if (tok[0] == '-') return static_cast<u64>(std::stoll(tok));
    return std::stoull(tok);
}

std::string run(const std::string &line) {
    std::vector<u64> st;
    std::istringstream in(line);
    std::string tok;
    while (in >> tok) {
        size_t n = st.size();
        if (auto f = OPS.find(tok); f != OPS.end()) {
            u64 b = st[n - 1], a = st[n - 2];
            if (b == 0 && DIVS.count(tok)) return "error";
            st.pop_back();
            st.back() = f->second(a, b);
        } else if (tok == "neg") st.back() = 0 - st.back();
        else if (tok == "not") st.back() = ~st.back();
        else if (tok == "dup") st.push_back(st[n - 1]);
        else if (tok == "drop") st.pop_back();
        else if (tok == "swap") std::swap(st[n - 1], st[n - 2]);
        else if (tok == "over") st.push_back(st[n - 2]);
        else st.push_back(literal(tok));
    }
    char buf[80];
    std::snprintf(buf, sizeof buf, "%" PRId64 " %" PRIu64 " %016" PRIx64, sv(st.back()), st.back(), st.back());
    return buf;
}

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::string line, out;
    try {
        std::getline(std::cin, line);
        int n = std::stoi(line);
        for (int i = 0; i < n && std::getline(std::cin, line); i++) out += run(line) + "\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    std::cout << out;
    return 0;
}
