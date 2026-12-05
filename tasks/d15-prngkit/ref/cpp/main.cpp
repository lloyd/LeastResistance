#include <array>
#include <bit>
#include <cstdint>
#include <exception>
#include <iostream>
#include <iterator>
#include <numeric>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using u64 = std::uint64_t;

namespace {

constexpr std::array<u64, 4> JUMP = {0x180EC6D33CFD0ABAULL, 0xD5A61266F0C9392CULL, 0xA9582618E03FC9AAULL,
                                     0x39ABDC4529B1661CULL};

class Xoshiro {
  public:
    void seed(u64 x) {
        for (auto &w : s_) {
            x += 0x9E3779B97F4A7C15ULL;
            u64 z = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            w = z ^ (z >> 31);
        }
    }

    u64 next() {
        u64 result = std::rotl(s_[1] * 5, 7) * 9, t = s_[1] << 17;
        s_[2] ^= s_[0];
        s_[3] ^= s_[1];
        s_[1] ^= s_[2];
        s_[0] ^= s_[3];
        s_[2] ^= t;
        s_[3] = std::rotl(s_[3], 45);
        return result;
    }

    void jump() {
        std::array<u64, 4> acc{};
        for (u64 word : JUMP)
            for (int b = 0; b < 64; b++) {
                if (word >> b & 1)
                    for (int i = 0; i < 4; i++) acc[i] ^= s_[i];
                next();
            }
        s_ = acc;
    }

    // Unsigned throughout: hi - lo + 1 overflows int64_t for wide ranges.
    std::int64_t range(std::int64_t lo, std::int64_t hi) {
        u64 span = static_cast<u64>(hi) - static_cast<u64>(lo) + 1;
        if (span == 0) return static_cast<std::int64_t>(next());
        auto m = static_cast<unsigned __int128>(next()) * span;
        if (static_cast<u64>(m) < span) {
            u64 t = (0 - span) % span;
            while (static_cast<u64>(m) < t) m = static_cast<unsigned __int128>(next()) * span;
        }
        return static_cast<std::int64_t>(static_cast<u64>(lo) + static_cast<u64>(m >> 64));
    }

  private:
    std::array<u64, 4> s_{};
};

u64 fnv(std::string_view text) {
    u64 h = 0xCBF29CE484222325ULL;
    for (unsigned char c : text) h = (h ^ c) * 0x100000001B3ULL;
    return h;
}

template <typename T> std::string join(const std::vector<T> &v) {
    std::string r;
    for (size_t i = 0; i < v.size(); i++) r += (i ? " " : "") + std::to_string(v[i]);
    return r;
}

}  // namespace

int main() {
    try {
        // std::string keeps NUL bytes and carriage returns; getline splits at '\n' only.
        std::string line, out;
        std::getline(std::cin, line);
        Xoshiro g;
        g.seed(std::stoull(line));
        std::getline(std::cin, line);
        int n = std::stoi(line);
        for (int c = 0; c < n && std::getline(std::cin, line); c++) {
            size_t sp = line.find(' ');
            std::string op = line.substr(0, sp);
            std::string_view arg = sp == std::string::npos ? std::string_view{} : std::string_view(line).substr(sp + 1);
            if (op == "next") {
                std::vector<std::int64_t> r(std::stoul(std::string(arg)));
                for (auto &v : r) v = static_cast<std::int64_t>(g.next());
                out += join(r) + "\n";
            } else if (op == "hash") {
                out += std::to_string(fnv(arg)) + "\n";
            } else if (op == "reseed") {
                g.seed(fnv(arg));
            } else if (op == "jump") {
                g.jump();
            } else if (op == "range") {
                std::string a(arg);
                size_t q = a.find(' ');
                out += std::to_string(g.range(std::stoll(a.substr(0, q)), std::stoll(a.substr(q + 1)))) + "\n";
            } else {
                std::vector<long> a(std::stoul(std::string(arg)));
                std::iota(a.begin(), a.end(), 0L);
                for (long i = static_cast<long>(a.size()) - 1; i > 0; i--) std::swap(a[i], a[g.range(0, i)]);
                out += join(a) + "\n";
            }
        }
        std::cout << out;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
