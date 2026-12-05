#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "docweave.hpp"

namespace {

struct NoMatch {};

struct Step {
    std::string line;
    std::vector<std::string> block;
};

std::vector<std::string> split(const std::string &s, const std::string &sep) {
    std::vector<std::string> out;
    std::size_t from = 0;
    for (auto at = s.find(sep); at != std::string::npos; at = s.find(sep, from)) {
        out.push_back(s.substr(from, at - from));
        from = at + sep.size();
    }
    out.push_back(s.substr(from));
    return out;
}

std::pair<std::string, std::string> split_eq(const std::string &s) {
    auto eq = s.find('=');
    if (eq == std::string::npos) return {s, ""};
    return {s.substr(0, eq), s.substr(eq + 1)};
}

std::string kind(const docweave::Error &e) {
    if (dynamic_cast<const docweave::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const docweave::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const docweave::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const docweave::Nesting *>(&e)) return "nesting";
    if (dynamic_cast<const docweave::Broken *>(&e)) return "broken";
    return "busy";
}

std::int64_t select(docweave::Client &client, const std::string &doc, const std::string &sel) {
    if (sel == "root") return client.@@dw_root(«doc»);
    auto [key, value] = split_eq(sel);
    auto found = client.@@dw_find(«doc, key, value»);
    if (found.empty()) throw NoMatch{};
    return found.front();
}

void add_rows(docweave::Client &client, const std::string &doc, std::int64_t node,
              const std::vector<std::string> &lines) {
    auto b = client.@@dw_graft(«doc, node, -1»);
    try {
        for (const auto &line : lines) {
            b.@@dw_open_row();
            for (const auto &cell : split(line, " | ")) b.@@dw_cell(«cell»);
            b.@@dw_close_row();
        }
        for (int attempt = 1;; attempt++) {
            try {
                b.@@dw_commit();
                return;
            } catch (const docweave::Busy &) {
                if (attempt == 3) throw;
            }
        }
    } catch (const docweave::Error &) {
        b.@@dw_abandon();
        throw;
    }
}

void run_step(docweave::Client &client, const std::string &doc, const Step &s) {
    auto f = split(s.line, " ");
    auto node = select(client, doc, f[1]);
    std::string rest;
    if (f.size() > 2) rest = s.line.substr(f[0].size() + f[1].size() + 2);
    if (f[0] == "add") {
        client.@@dw_insert_para(«doc, node, -1, rest»);
    } else if (f[0] == "rows") {
        add_rows(client, doc, node, s.block);
    } else if (f[0] == "title") {
        client.@@dw_set_text(«doc, node, rest»);
    } else if (f[0] == "drop") {
        client.@@dw_delete(«doc, node»);
    } else {
        auto [key, value] = split_eq(rest);
        client.@@dw_set_attr(«doc, node, key, value»);
    }
}

// Edits go to a copy, so a failed job only has to throw the copy away and the
// original keeps its id counter untouched.
std::string job(docweave::Client &client, const std::string &doc, const std::vector<Step> &steps) {
    const std::string wip = doc + "_wip";
    try {
        client.@@dw_copy(«doc, wip»);
    } catch (const docweave::Error &e) {
        return doc + ": " + kind(e);
    }
    for (std::size_t k = 0; k < steps.size(); k++) {
        std::string why;
        try {
            run_step(client, wip, steps[k]);
            continue;
        } catch (const docweave::Error &e) {
            why = kind(e);
        } catch (const NoMatch &) {
            why = "no match";
        }
        client.@@dw_drop(«wip»);
        return doc + ": failed at step " + std::to_string(k + 1) + " (" + why + ")";
    }
    auto size = client.@@dw_size(«wip»);
    client.@@dw_drop(«doc»);
    client.@@dw_rename(«wip, doc»);
    return doc + ": ok, " + std::to_string(size) + " nodes";
}

void run() {
    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);) lines.push_back(line);
    auto client = docweave::connect();
    std::ostringstream out;
    for (std::size_t i = 0; i < lines.size();) {
        const std::string doc = lines[i++].substr(4);
        std::vector<Step> steps;
        while (lines[i] != "done") {
            Step s{lines[i++], {}};
            if (s.line.rfind("rows ", 0) == 0) {
                while (lines[i] != "end") s.block.push_back(lines[i++]);
                i++;
            }
            steps.push_back(s);
        }
        i++;
        out << job(client, doc, steps) << "\n";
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
