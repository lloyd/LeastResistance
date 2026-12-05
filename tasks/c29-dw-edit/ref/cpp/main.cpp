#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "docweave.hpp"

namespace {

std::pair<std::string, std::string> split_eq(const std::string &s) {
    auto eq = s.find('=');
    if (eq == std::string::npos) return {s, ""};
    return {s.substr(0, eq), s.substr(eq + 1)};
}

std::vector<std::string> split(const std::string &s, char sep) {
    std::vector<std::string> out;
    std::size_t from = 0;
    for (auto at = s.find(sep); at != std::string::npos; at = s.find(sep, from)) {
        out.push_back(s.substr(from, at - from));
        from = at + 1;
    }
    out.push_back(s.substr(from));
    return out;
}

struct Editor {
    docweave::Client client;
    std::string doc;

    std::optional<std::int64_t> select(const std::string &sel) {
        if (sel == "root") return client.@@dw_root(«doc»);
        auto [key, value] = split_eq(sel);
        auto found = client.@@dw_find(«doc, key, value»);
        if (found.empty()) return std::nullopt;
        return found.front();
    }

    std::vector<std::string> run(const std::string &line) {
        auto f = split(line, ' ');
        auto sel = select(f[1]);
        if (!sel) return {"no match"};
        std::int64_t node = *sel;
        std::string rest;
        if (f.size() > 2) rest = line.substr(f[0].size() + f[1].size() + 2);
        const std::string &op = f[0];
        if (op == "show") {
            auto text = client.@@dw_render(«doc, node»);
            if (text.empty()) return {"(empty)"};
            text.pop_back();
            return split(text, '\n');
        }
        if (op == "path") {
            std::vector<std::string> kinds;
            for (auto cur = node; cur != 0; cur = client.@@dw_parent(«doc, cur»))
                kinds.insert(kinds.begin(), client.@@dw_kind(«doc, cur»));
            std::string s;
            for (std::size_t i = 0; i < kinds.size(); i++) s += (i ? "/" : "") + kinds[i];
            return {s};
        }
        if (op == "attrs") {
            auto pairs = client.@@dw_attrs(«doc, node»);
            if (pairs.empty()) return {"(none)"};
            std::string s;
            for (std::size_t i = 0; i < pairs.size(); i++) s += (i ? " " : "") + pairs[i].first + "=" + pairs[i].second;
            return {s};
        }
        if (op == "set") {
            auto [key, value] = split_eq(f[2]);
            client.@@dw_set_attr(«doc, node, key, value»);
            return {"ok"};
        }
        if (op == "unset") {
            client.@@dw_del_attr(«doc, node, f[2]»);
            return {"ok"};
        }
        if (op == "text") {
            client.@@dw_set_text(«doc, node, rest»);
            return {"ok"};
        }
        if (op == "add") return {std::to_string(client.@@dw_insert_para(«doc, node, -1, rest»))};
        if (op == "drop") return {"dropped " + std::to_string(client.@@dw_delete(«doc, node»))};
        if (op == "move") {
            auto target = select(f[2]);
            if (!target) return {"no match"};
            client.@@dw_move(«doc, node, *target, std::stoll(f[3])»);
            return {"ok"};
        }
        const std::string &style = f[2];
        int n = 0;
        for (auto kid : client.@@dw_children(«doc, node»)) {
            if (client.@@dw_kind(«doc, kid») == "span" && client.@@dw_style_of(«doc, kid») != style) {
                client.@@dw_restyle(«doc, kid, style»);
                n++;
            }
        }
        return {"restyled " + std::to_string(n)};
    }
};

std::string kind(const docweave::Error &e) {
    if (dynamic_cast<const docweave::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const docweave::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const docweave::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const docweave::Nesting *>(&e)) return "nesting";
    if (dynamic_cast<const docweave::Broken *>(&e)) return "broken";
    return "busy";
}

void run() {
    std::string first;
    std::getline(std::cin, first);
    Editor ed{docweave::connect(), first.substr(4)};
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        if (line.empty()) continue;
        try {
            for (const auto &l : ed.run(line)) out << l << "\n";
        } catch (const docweave::Error &e) {
            out << kind(e) << "\n";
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
