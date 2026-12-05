#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "kvtape.hpp"

namespace {

struct Failed {
    std::string kind;
};

class Group {
  public:
    explicit Group(kvtape::Client &client) : client_(client) {}

    std::string run(const std::vector<std::vector<std::string>> &ops) {
        for (std::size_t n = 0; n < ops.size(); n++) {
            std::string kind;
            try {
                apply(ops[n]);
                continue;
            } catch (const kvtape::Invalid &) {
                kind = "invalid";
            } catch (const kvtape::NotFound &) {
                kind = "not_found";
            } catch (const kvtape::Conflict &) {
                kind = "conflict";
            } catch (const Failed &f) {
                kind = f.kind;
            }
            for (const auto &[tape, at] : marks_) client_.@@rewind(«tape, at»);
            return "failed " + std::to_string(n + 1) + " " + kind + " undone " + std::to_string(written_);
        }
        return "ok " + std::to_string(written_);
    }

  private:
    kvtape::Client &client_;
    std::vector<std::pair<std::string, std::int64_t>> marks_;
    std::int64_t written_ = 0;

    void mark(const std::string &tape) {
        for (const auto &m : marks_)
            if (m.first == tape) return;
        auto at = client_.@@mark(«tape»);
        marks_.emplace_back(tape, at);
    }

    void apply(const std::vector<std::string> &f) {
        const std::string &op = f.at(0);
        if (op == "set") {
            mark(f.at(1));
            client_.@@put(«f.at(1), f.at(2), std::stoll(f.at(3))»);
            written_++;
        } else if (op == "del") {
            mark(f.at(1));
            client_.@@remove(«f.at(1), f.at(2)»);
            written_++;
        } else if (op == "add") {
            mark(f.at(1));
            std::int64_t value = client_.@@get(«f.at(1), f.at(2)») + std::stoll(f.at(3));
            client_.@@put(«f.at(1), f.at(2), value»);
            written_++;
        } else if (op == "move") {
            const std::string &src = f.at(1), &dst = f.at(2), &key = f.at(3);
            mark(src);
            mark(dst);
            std::int64_t value = client_.@@get(«src, key»);
            client_.@@put(«dst, key, value»);
            written_++;
            client_.@@remove(«src, key»);
            written_++;
        } else if (op == "expect") {
            if (client_.@@get(«f.at(1), f.at(2)») != std::stoll(f.at(3))) throw Failed{"mismatch"};
        } else if (op == "abort") {
            throw Failed{"aborted"};
        }
    }
};

std::string top(kvtape::Client &client, const std::string &cmd, const std::string &tape) {
    try {
        if (cmd == "check") {
            auto records = client.@@records(«tape»);
            auto live = client.@@size(«tape»);
            return tape + " records " + std::to_string(records) + " live " + std::to_string(live);
        }
        return tape + " dropped " + std::to_string(client.@@compact(«tape»));
    } catch (const kvtape::NotFound &) {
        return tape + " missing";
    } catch (const kvtape::Invalid &) {
        return tape + " invalid";
    }
}

void run() {
    auto client = kvtape::connect();
    std::ostringstream out;
    std::string label;
    bool in_group = false;
    std::vector<std::vector<std::string>> ops;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (f.empty()) continue;
        if (in_group && f[0] == "end") {
            out << label << " " << Group(client).run(ops) << "\n";
            in_group = false;
        } else if (in_group) {
            ops.push_back(f);
        } else if (f[0] == "begin") {
            label = f.at(1);
            ops.clear();
            in_group = true;
        } else {
            out << top(client, f[0], f.at(1)) << "\n";
        }
    }
    std::cout << out.str();
}

}  // namespace

int main() {
    try {
        run();
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
