#include <algorithm>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

namespace {

struct Key {
    size_t col;
    char typ;
    bool desc;
};

using Val = std::variant<std::string, long long, double>;

Val convert(char typ, const std::string &f) {
    switch (typ) {
    case 's':
        return f;
    case 'i': {
        std::string s = f;
        for (char &c : s)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        return s;
    }
    case 'n':
        return std::stoll(f);
    case 'f':
        // std::stod throws on overflow; strtod returns the signed infinity.
        return std::strtod(f.c_str(), nullptr);
    default: {
        long long n = 0;
        for (unsigned char c : f) n += (c & 0xC0) != 0x80;
        return n;
    }
    }
}

std::vector<std::string> split(const std::string &s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    std::istringstream in(s);
    while (std::getline(in, cur, sep)) out.push_back(cur);
    if (s.empty() || s.back() == sep) out.emplace_back();
    return out;
}

}  // namespace

int main() {
    try {
        std::ios::sync_with_stdio(false);
        std::string line;
        std::getline(std::cin, line);
        size_t n = std::stoul(line);
        std::getline(std::cin, line);
        std::vector<Key> keys;
        for (const auto &k : split(line, ',')) {
            bool desc = k.back() == '-';
            std::string body = desc ? k.substr(0, k.size() - 1) : k;
            keys.push_back({std::stoul(body) - 1, body.back(), desc});
        }
        struct Rec {
            std::string line;
            std::vector<Val> vals;
        };
        std::vector<Rec> recs;
        for (size_t i = 0; i < n && std::getline(std::cin, line); i++) {
            auto fields = split(line, '|');
            Rec r{line, {}};
            for (const auto &k : keys) r.vals.push_back(convert(k.typ, fields[k.col]));
            recs.push_back(std::move(r));
        }
        // std::sort is not stable; std::string compares bytes as unsigned char, which is UTF-8 order.
        std::stable_sort(recs.begin(), recs.end(), [&](const Rec &a, const Rec &b) {
            for (size_t j = 0; j < keys.size(); j++) {
                const Val &x = a.vals[j], &y = b.vals[j];
                if (x < y) return !keys[j].desc;
                if (y < x) return keys[j].desc;
            }
            return false;
        });
        std::string out;
        for (const auto &r : recs) out += r.line + "\n";
        std::cout << out;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
