#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ledger.hpp"

static const std::vector<std::string> kTypes = {"asset", "liability", "equity", "income", "expense"};

static std::string money(std::int64_t v, std::int64_t scale) {
    if (scale == 0) return std::to_string(v);
    std::int64_t unit = 1;
    for (std::int64_t i = 0; i < scale; i++) unit *= 10;
    std::int64_t a = v < 0 ? -v : v;
    std::ostringstream s;
    s << (v < 0 ? "-" : "") << a / unit << '.' << std::setw(static_cast<int>(scale)) << std::setfill('0') << a % unit;
    return s.str();
}

class Chart {
  public:
    explicit Chart(std::ostringstream &out) : client_(ledger::connect()), out_(out) {}

    ledger::Client &client() { return client_; }
    std::int64_t scale(const std::string &code) const { return scales_.at(code); }

    std::vector<std::string> children(const std::string &parent) {
        std::vector<std::string> names;
        std::string after;
        for (;;) {
            auto page = client_.@@lg_children(«parent, after, 100»);
            names.insert(names.end(), page.begin(), page.end());
            if (page.size() < 100) return names;
            after = page.back();
        }
    }

    std::pair<std::string, std::int64_t> tree(const std::string &name, std::int64_t as_of) {
        auto code = client_.@@lg_account_currency(«name»);
        if (!scales_.count(code)) scales_[code] = client_.@@lg_currency_scale(«code»);
        return {code, show(name, 0, code, as_of)};
    }

  private:
    ledger::Client client_;
    std::ostringstream &out_;
    std::map<std::string, std::int64_t> scales_;

    std::int64_t show(const std::string &name, std::size_t depth, const std::string &code, std::int64_t as_of) {
        auto total = client_.@@lg_rollup(«name, as_of»);
        bool closed = client_.@@lg_account_closed(«name»);
        out_ << std::string(2 * depth, ' ') << name << " " << money(total, scales_.at(code)) << " " << code << (closed ? " closed" : "")
             << "\n";
        for (const auto &child : children(name)) show(child, depth + 1, code, as_of);
        return total;
    }
};

static void run() {
    std::ostringstream out;
    Chart chart(out);
    auto last = chart.client().@@lg_last_seq();
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string first, root;
        if (!(in >> first)) continue;
        in >> root;
        std::int64_t as_of = -1;
        if (first == "last") {
            as_of = last;
        } else if (first.find_first_not_of("-0123456789") == std::string::npos && first.size() < 18) {
            auto v = std::stoll(first);
            if (v >= 0 && v <= last) as_of = v;
        }
        if (as_of < 0) {
            out << "as of " << first << ": invalid\n";
            continue;
        }
        out << "as of " << as_of << "\n";
        if (!root.empty()) {
            try {
                chart.tree(root, as_of);
            } catch (const ledger::Invalid &) {
                out << root << ": invalid\n";
            } catch (const ledger::NotFound &) {
                out << root << ": not found\n";
            }
            continue;
        }
        std::map<std::pair<std::size_t, std::string>, std::int64_t> totals;
        for (const auto &name : chart.children("")) {
            auto kind = chart.client().@@lg_account_type(«name»);
            auto [code, total] = chart.tree(name, as_of);
            std::size_t rank = 0;
            while (kTypes[rank] != kind) rank++;
            totals[{rank, code}] += total;
        }
        for (const auto &[k, total] : totals) out << "total " << kTypes[k.first] << " " << k.second << " " << money(total, chart.scale(k.second)) << "\n";
    }
    std::cout << out.str();
}

int main() {
    try {
        run();
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
