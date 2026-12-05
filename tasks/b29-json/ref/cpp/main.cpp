#include <cstdint>
#include <cstdio>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

struct Fail {
    size_t at;
    std::string msg;
};

using Parsed = std::pair<std::string, size_t>;

static std::string s;

static Fail unexpected(size_t i) { return {i, i >= s.size() ? "unexpected end of input" : "unexpected character"}; }

static bool at(size_t i, char c) { return i < s.size() && s[i] == c; }

static bool is_digit(size_t i) { return i < s.size() && s[i] >= '0' && s[i] <= '9'; }

static size_t skip_ws(size_t i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
    return i;
}

static std::string hex(uint32_t u) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "\\u%04x", u);
    return buf;
}

static std::string quote(const std::string &str) {
    std::string out = "\"";
    for (size_t i = 0; i < str.size();) {
        auto b = static_cast<unsigned char>(str[i++]);
        int extra = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : b >= 0x80 ? 1 : 0;
        uint32_t cp = extra ? b & (0x3fU >> extra) : b;
        for (int k = 0; k < extra; k++) cp = (cp << 6) | (static_cast<unsigned char>(str[i++]) & 63U);
        switch (cp) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (cp >= 0x20 && cp < 0x7f) out += static_cast<char>(cp);
                else if (cp < 0x10000) out += hex(cp);
                else out += hex(0xd800 + ((cp - 0x10000) >> 10)) + hex(0xdc00 + ((cp - 0x10000) & 0x3ff));
        }
    }
    return out + '"';
}

static void put_utf8(std::string &out, uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
        return;
    }
    int extra = cp < 0x800 ? 1 : cp < 0x10000 ? 2 : 3;
    static const uint32_t lead[] = {0, 0xc0, 0xe0, 0xf0};
    out += static_cast<char>(lead[extra] | (cp >> (6 * extra)));
    for (int k = extra - 1; k >= 0; k--) out += static_cast<char>(0x80 | ((cp >> (6 * k)) & 63));
}

// The code unit of a well-formed \u escape at i, or -1.
static long hex4(size_t i) {
    if (i + 6 > s.size() || s.compare(i, 2, "\\u") != 0) return -1;
    long u = 0;
    for (size_t k = i + 2; k < i + 6; k++) {
        char c = s[k];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return -1;
        u = u * 16 + d;
    }
    return u;
}

static Parsed string(size_t i) {
    std::string out;
    for (i++;;) {
        size_t j = i;
        while (j < s.size() && s[j] != '"' && s[j] != '\\' && static_cast<unsigned char>(s[j]) >= 0x20) j++;
        out.append(s, i, j - i);
        i = j;
        if (i >= s.size()) throw unexpected(i);
        if (s[i] == '"') return {out, i + 1};
        if (s[i] != '\\') throw Fail{i, "control character in string"};
        static const std::string from = "\"\\/bfnrt", to = "\"\\/\b\f\n\r\t";
        size_t e = i + 1 < s.size() ? from.find(s[i + 1]) : std::string::npos;
        if (e != std::string::npos) {
            out += to[e];
            i += 2;
            continue;
        }
        long u = hex4(i);
        if (u < 0) throw Fail{i, "invalid escape"};
        if (u >= 0xd800 && u <= 0xdfff) {
            long lo = hex4(i + 6);
            if (u >= 0xdc00 || lo < 0xdc00 || lo > 0xdfff) throw Fail{i, "invalid surrogate"};
            u = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
            i += 6;
        }
        put_utf8(out, static_cast<uint32_t>(u));
        i += 6;
    }
}

static size_t digits(size_t i) {
    size_t j = i;
    while (is_digit(j)) j++;
    if (j == i) throw unexpected(i);
    return j;
}

// The value is mantissa * 10^exp; it is checked as a decimal string.
static Parsed number(size_t start) {
    bool neg = at(start, '-');
    size_t i = start + (neg ? 1 : 0), int_start = i;
    i = at(i, '0') ? i + 1 : digits(i);
    std::string mantissa = s.substr(int_start, i - int_start);
    long long exp = 0;
    if (at(i, '.')) {
        size_t j = digits(i + 1);
        mantissa += s.substr(i + 1, j - i - 1);
        exp -= static_cast<long long>(j - i - 1);
        i = j;
    }
    if (at(i, 'e') || at(i, 'E')) {
        size_t j = i + 1 + (at(i + 1, '+') || at(i + 1, '-') ? 1 : 0);
        size_t k = digits(j);
        exp += std::stoll(s.substr(i + 1, k - i - 1));
        i = k;
    }
    size_t first = mantissa.find_first_not_of('0');
    if (first == std::string::npos) return {"0", i};
    size_t last = mantissa.find_last_not_of('0');
    exp += static_cast<long long>(mantissa.size() - last - 1);
    std::string text = mantissa.substr(first, last - first + 1);
    if (exp < 0) throw Fail{start, "number is not an integer"};
    if (static_cast<long long>(text.size()) + exp > 19) throw Fail{start, "number out of range"};
    text.append(static_cast<size_t>(exp), '0');
    if (text.size() == 19 && text > (neg ? "9223372036854775808" : "9223372036854775807"))
        throw Fail{start, "number out of range"};
    return {(neg ? "-" : "") + text, i};
}

static Parsed value(size_t i) {
    i = skip_ws(i);
    if (at(i, '{')) {
        std::map<std::string, std::string> members;
        i = skip_ws(i + 1);
        if (at(i, '}')) return {"{}", i + 1};
        for (;;) {
            i = skip_ws(i);
            if (!at(i, '"')) throw unexpected(i);
            auto [key, j] = string(i);
            if (members.contains(key)) throw Fail{i, "duplicate key"};
            i = skip_ws(j);
            if (!at(i, ':')) throw unexpected(i);
            auto [v, k] = value(i + 1);
            members.emplace(std::move(key), std::move(v));
            i = skip_ws(k);
            if (at(i, '}')) {
                std::string out = "{";
                for (const auto &[mk, mv] : members) out += (out.size() > 1 ? "," : "") + quote(mk) + ":" + mv;
                return {out + "}", i + 1};
            }
            if (!at(i, ',')) throw unexpected(i);
            i++;
        }
    }
    if (at(i, '[')) {
        std::string out = "[";
        i = skip_ws(i + 1);
        if (at(i, ']')) return {"[]", i + 1};
        for (;;) {
            auto [v, j] = value(i);
            out += (out.size() > 1 ? "," : "") + v;
            i = skip_ws(j);
            if (at(i, ']')) return {out + "]", i + 1};
            if (!at(i, ',')) throw unexpected(i);
            i++;
        }
    }
    if (at(i, '"')) {
        auto [str, j] = string(i);
        return {quote(str), j};
    }
    if (at(i, '-') || is_digit(i)) return number(i);
    for (std::string word : {"true", "false", "null"}) {
        if (!at(i, word[0])) continue;
        for (size_t k = 0; k < word.size(); k++)
            if (!at(i + k, word[k])) throw unexpected(i + k);
        return {word, i + word.size()};
    }
    throw unexpected(i);
}

int main() {
    s.assign(std::istreambuf_iterator<char>(std::cin), {});
    try {
        auto [out, end] = value(0);
        end = skip_ws(end);
        if (end < s.size()) throw unexpected(end);
        std::cout << out << '\n';
    } catch (const Fail &e) {
        std::cout << "error at offset " << e.at << ": " << e.msg << '\n';
    }
}
