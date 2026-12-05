#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

struct Filter {
    size_t n;
    int count = 0;
    std::vector<uint8_t> occ, cont, shf;
    std::vector<uint64_t> rem;

    explicit Filter(size_t size) : n(size), occ(size), cont(size), shf(size), rem(size) {}

    size_t next(size_t i) const { return (i + 1) & (n - 1); }
    bool used(size_t i) const { return occ[i] | cont[i] | shf[i]; }

    size_t run_start(size_t x) const {
        size_t b = x;
        while (shf[b]) b = (b - 1) & (n - 1);
        size_t s = b;
        while (b != x) {
            do s = next(s); while (cont[s]);
            do b = next(b); while (!occ[b]);
        }
        return s;
    }

    bool lookup(size_t x, uint64_t v) const {
        if (!occ[x]) return false;
        size_t p = run_start(x);
        do {
            if (rem[p] == v) return true;
            p = next(p);
        } while (cont[p]);
        return false;
    }

    bool insert(size_t x, uint64_t v) {
        if (!used(x)) {
            occ[x] = 1;
            rem[x] = v;
            count++;
            return true;
        }
        bool had = occ[x];
        occ[x] = 1;
        size_t s = run_start(x), p = s;
        if (had) {
            while (rem[p] < v && cont[next(p)]) p = next(p);
            if (rem[p] == v) return false;
            if (rem[p] < v) p = next(p);
        }
        uint64_t r = v;
        uint8_t c = had && p != s, sh = p != x;
        for (size_t i = p;; i = next(i)) {
            bool empty = !used(i);
            std::swap(r, rem[i]);
            std::swap(c, cont[i]);
            shf[i] = sh;
            sh = 1;
            if (empty) break;
        }
        if (had && p == s) cont[next(s)] = 1;
        count++;
        return true;
    }

    std::vector<std::pair<size_t, uint64_t>> fingerprints() const {
        std::vector<std::pair<size_t, uint64_t>> out;
        for (size_t x = 0; x < n; x++) {
            if (!occ[x]) continue;
            size_t p = run_start(x);
            do {
                out.emplace_back(x, rem[p]);
                p = next(p);
            } while (cont[p]);
        }
        return out;
    }
};

int main() {
    std::ios::sync_with_stdio(false);
    int qbits = 0, rbits = 0, ops = 0;
    std::cin >> qbits >> rbits >> ops;
    std::vector<Filter> filters(2, Filter(size_t{1} << qbits));
    std::string op, name;
    while (ops-- > 0 && std::cin >> op >> name) {
        Filter& f = filters[name[0] - 'A'];
        if (op == "count") {
            std::cout << f.count << '\n';
        } else if (op == "dump") {
            std::cout << name << ':';
            for (size_t i = 0; i < f.n; i++) {
                if (f.used(i)) std::cout << ' ' << +f.occ[i] << +f.cont[i] << +f.shf[i] << ':' << f.rem[i];
                else std::cout << " .";
            }
            std::cout << '\n';
        } else if (op == "merge") {
            std::cin >> name;
            int added = 0;
            for (auto [x, v] : filters[name[0] - 'A'].fingerprints()) added += f.insert(x, v);
            std::cout << added << '\n';
        } else {
            uint64_t z = 0;
            std::cin >> z;
            z += 0x9E3779B97F4A7C15ULL;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            uint64_t fp = (z ^ (z >> 31)) >> (64 - qbits - rbits);
            size_t x = fp >> rbits;
            uint64_t v = fp & ((uint64_t{1} << rbits) - 1);
            if (op == "insert") std::cout << (f.insert(x, v) ? "ok\n" : "dup\n");
            else std::cout << (f.lookup(x, v) ? "yes\n" : "no\n");
        }
    }
}
