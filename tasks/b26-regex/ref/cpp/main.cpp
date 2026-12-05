#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

constexpr uint32_t ALL = (1u << 26) - 1;

struct Nfa {
    std::string pat;
    size_t pos = 0;
    std::vector<uint32_t> mask;
    std::vector<int> out;
    std::vector<std::vector<int>> eps;
    using Frag = std::pair<int, int>;

    explicit Nfa(std::string p) : pat(std::move(p) + '\0') {}

    int node(uint32_t m = 0, int o = -1) {
        mask.push_back(m);
        out.push_back(o);
        eps.emplace_back();
        return static_cast<int>(mask.size()) - 1;
    }

    Frag alt() {
        auto [s, e] = seq();
        while (pat[pos] == '|') {
            pos++;
            auto [gs, ge] = seq();
            int s2 = node(), e2 = node();
            eps[s2] = {s, gs};
            eps[e].push_back(e2);
            eps[ge].push_back(e2);
            s = s2;
            e = e2;
        }
        return {s, e};
    }

    Frag seq() {
        int s = node(), e = s;
        while (pat[pos] != '\0' && pat[pos] != '|' && pat[pos] != ')') {
            auto [gs, ge] = piece();
            eps[e].push_back(gs);
            e = ge;
        }
        return {s, e};
    }

    Frag piece() {
        auto [s, e] = atom();
        char q = pat[pos];
        if (q == '*') {
            pos++;
            int s2 = node(), e2 = node();
            eps[s2] = {s, e2};
            eps[e].insert(eps[e].end(), {s, e2});
            return {s2, e2};
        }
        if (q == '+') {
            pos++;
            int e2 = node();
            eps[e].insert(eps[e].end(), {s, e2});
            return {s, e2};
        }
        if (q == '?') {
            pos++;
            int s2 = node();
            eps[s2] = {s, e};
            return {s2, e};
        }
        return {s, e};
    }

    Frag atom() {
        char c = pat[pos++];
        uint32_t m = 0;
        if (c == '(') {
            Frag f = alt();
            pos++;
            return f;
        }
        if (c == '.') {
            m = ALL;
        } else if (c == '[') {
            bool neg = pat[pos] == '^';
            pos += neg ? 1 : 0;
            while (pat[pos] != ']') {
                char lo = pat[pos], hi = lo;
                if (pat[pos + 1] == '-') {
                    hi = pat[pos + 2];
                    pos += 2;
                }
                pos++;
                for (char k = lo; k <= hi; k++) m |= 1u << (k - 'a');
            }
            pos++;
            if (neg) m = ALL & ~m;
        } else {
            m = 1u << (c - 'a');
        }
        int e = node();
        return {node(m, e), e};
    }
};

std::string search(const std::string &pat, const std::string &s) {
    Nfa nfa(pat);
    auto [start, accept] = nfa.alt();
    std::vector<int> seen(nfa.mask.size(), 0);
    int stamp = 0;
    auto closure = [&](const std::vector<int> &states) {
        std::vector<int> list, stack;
        stamp++;
        for (int t : states) {
            if (seen[t] != stamp) {
                seen[t] = stamp;
                stack.push_back(t);
            }
        }
        while (!stack.empty()) {
            int u = stack.back();
            stack.pop_back();
            list.push_back(u);
            for (int t : nfa.eps[u]) {
                if (seen[t] != stamp) {
                    seen[t] = stamp;
                    stack.push_back(t);
                }
            }
        }
        return list;
    };
    for (size_t i = 0; i <= s.size(); i++) {
        auto cur = closure({start});
        long best = seen[accept] == stamp ? static_cast<long>(i) : -1;
        for (size_t j = i; j < s.size() && !cur.empty(); j++) {
            uint32_t bit = 1u << (s[j] - 'a');
            std::vector<int> next;
            for (int t : cur) {
                if ((nfa.mask[t] & bit) != 0) next.push_back(nfa.out[t]);
            }
            cur = closure(next);
            if (seen[accept] == stamp) best = static_cast<long>(j + 1);
        }
        if (best >= 0) return std::to_string(i) + " " + std::to_string(best);
    }
    return "none";
}

int main() {
    int q = 0;
    std::string pat, s;
    std::cin >> q;
    std::getline(std::cin, s);
    while (q-- > 0 && std::getline(std::cin, pat) && std::getline(std::cin, s)) {
        std::cout << search(pat, s) << '\n';
    }
}
