#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "docweave.hpp"

namespace {

constexpr std::int64_t kPage = 50;

std::vector<std::string> names(docweave::Client &client, const std::vector<std::string> &lines) {
    std::vector<std::string> out;
    for (const auto &line : lines) {
        if (line != "*") {
            out.push_back(line);
            continue;
        }
        std::string after;
        for (;;) {
            auto page = client.@@dw_docs(«after, kPage»);
            out.insert(out.end(), page.begin(), page.end());
            if (static_cast<std::int64_t>(page.size()) < kPage) break;
            after = page.back();
        }
    }
    return out;
}

std::vector<docweave::Step> walk(docweave::Client &client, const std::string &name) {
    std::vector<docweave::Step> steps;
    std::int64_t after = 0;
    for (;;) {
        auto page = client.@@dw_walk(«name, after, kPage»);
        steps.insert(steps.end(), page.begin(), page.end());
        if (static_cast<std::int64_t>(page.size()) < kPage) return steps;
        after = page.back().id;
    }
}

void outline(docweave::Client &client, const std::string &name, std::ostream &out) {
    std::vector<docweave::Step> steps;
    try {
        steps = walk(client, name);
    } catch (const docweave::Invalid &) {
        out << name << ": invalid\n";
        return;
    } catch (const docweave::NotFound &) {
        out << name << ": not_found\n";
        return;
    }
    out << name << ": " << steps.size() << " nodes\n";
    std::vector<int> numbers;
    std::map<std::int64_t, docweave::Step> last;
    std::vector<std::tuple<std::int64_t, std::string, std::string>> rows;
    std::map<std::int64_t, int> paras;
    for (const auto &s : steps) {
        last[s.depth] = s;
        if (s.kind == "section") {
            numbers.resize(std::min(numbers.size(), static_cast<std::size_t>(s.depth)));
            if (numbers.size() == static_cast<std::size_t>(s.depth)) numbers.back()++;
            else numbers.push_back(1);
            std::string number;
            for (std::size_t i = 0; i < numbers.size(); i++) number += (i ? "." : "") + std::to_string(numbers[i]);
            rows.emplace_back(s.id, number, client.@@dw_text_of(«name, s.id»));
        } else if (s.kind == "para" && last[s.depth - 1].kind == "section") {
            paras[last[s.depth - 1].id]++;
        }
    }
    for (const auto &[node, number, title] : rows) out << number << " " << title << " (" << paras[node] << ")\n";
}

void run() {
    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);)
        if (!line.empty()) lines.push_back(line);
    auto client = docweave::connect();
    std::ostringstream out;
    for (const auto &name : names(client, lines)) outline(client, name, out);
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
