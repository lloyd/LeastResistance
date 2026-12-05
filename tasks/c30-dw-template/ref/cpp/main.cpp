#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "docweave.hpp"

namespace {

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

std::string kind(const docweave::Error &e) {
    if (dynamic_cast<const docweave::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const docweave::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const docweave::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const docweave::Nesting *>(&e)) return "nesting";
    if (dynamic_cast<const docweave::Broken *>(&e)) return "broken";
    return "busy";
}

std::string add(docweave::Client &client, const std::string &doc, const std::string &slot,
                const std::vector<std::string> &lines, bool rows) {
    auto found = client.@@dw_find(«doc, "slot", slot»);
    if (found.empty()) return slot + ": no match";
    auto b = client.@@dw_graft(«doc, found.front(), -1»);
    try {
        for (const auto &line : lines) {
            if (rows) {
                b.@@dw_open_row();
                for (const auto &cell : split(line, " | ")) b.@@dw_cell(«cell»);
                b.@@dw_close_row();
            } else {
                b.@@dw_item(«line»);
            }
        }
        auto last = b.@@dw_last_id();
        auto made = b.@@dw_commit();
        return slot + ": added " + std::to_string(made) + ", last " + std::to_string(last);
    } catch (const docweave::Error &) {
        b.@@dw_abandon();
        throw;
    }
}

std::string fill(docweave::Client &client, const std::string &doc, const std::string &slot, const std::string &text) {
    auto found = client.@@dw_find(«doc, "slot", slot»);
    if (found.empty()) return slot + ": no match";
    for (auto node : found) client.@@dw_set_text(«doc, node, text»);
    return slot + ": filled " + std::to_string(found.size());
}

void run() {
    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);) lines.push_back(line);
    auto client = docweave::connect();
    std::ostringstream out;
    std::string doc;
    bool live = false;
    for (std::size_t i = 0; i < lines.size();) {
        const std::string line = lines[i++];
        auto f = split(line, " ");
        std::vector<std::string> block;
        if (f[0] == "rows" || f[0] == "items") {
            while (lines[i] != "end") block.push_back(lines[i++]);
            i++;
        }
        if (f[0] == "use") {
            doc = f[3];
            live = true;
            try {
                client.@@dw_copy(«f[1], doc»);
            } catch (const docweave::Error &e) {
                out << doc << ": " << kind(e) << "\n";
                live = false;
            }
            continue;
        }
        if (!live) continue;
        if (f[0] == "done") {
            out << doc << ": " << client.@@dw_size(«doc») << " nodes\n";
            auto root = client.@@dw_root(«doc»);
            out << client.@@dw_render(«doc, root»);
            live = false;
            continue;
        }
        const std::string slot = f[1];
        try {
            if (f[0] == "fill")
                out << fill(client, doc, slot, line.substr(f[0].size() + slot.size() + 2)) << "\n";
            else
                out << add(client, doc, slot, block, f[0] == "rows") << "\n";
        } catch (const docweave::Error &e) {
            out << slot << ": " << kind(e) << "\n";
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
