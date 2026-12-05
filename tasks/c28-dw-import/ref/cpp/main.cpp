#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "docweave.hpp"

namespace {

std::vector<std::pair<std::string, std::string>> segments(const std::string &text) {
    std::vector<std::pair<std::string, std::string>> out;
    std::string plain;
    for (std::size_t i = 0; i < text.size();) {
        char ch = text[i];
        std::string style = ch == '*' ? "bold" : ch == '_' ? "italic" : ch == '`' ? "code" : "";
        auto j = style.empty() ? std::string::npos : text.find(ch, i + 1);
        if (j != std::string::npos && j > i + 1) {
            if (!plain.empty()) out.emplace_back("plain", plain);
            plain.clear();
            out.emplace_back(style, text.substr(i + 1, j - i - 1));
            i = j + 1;
        } else {
            plain += ch;
            i++;
        }
    }
    if (!plain.empty()) out.emplace_back("plain", plain);
    return out;
}

enum class Holder { Para, Item, Cell };

struct Import {
    docweave::Builder b;
    int sections = 0;
    std::string block;

    void inline_text(Holder h, const std::string &text) {
        auto segs = segments(text);
        if (segs.size() == 1 && segs[0].first == "plain") {
            const std::string &t = segs[0].second;
            if (h == Holder::Para) b.@@dw_para(«t»);
            else if (h == Holder::Item) b.@@dw_item(«t»);
            else b.@@dw_cell(«t»);
            return;
        }
        if (h == Holder::Para) b.@@dw_open_para();
        else if (h == Holder::Item) b.@@dw_open_item();
        else b.@@dw_open_cell();
        for (const auto &[style, t] : segs) {
            if (style == "plain") b.@@dw_plain(«t»);
            else b.@@dw_styled(«t, style»);
        }
        if (h == Holder::Para) b.@@dw_close_para();
        else if (h == Holder::Item) b.@@dw_close_item();
        else b.@@dw_close_cell();
    }

    void end_block() {
        if (block == "row") b.@@dw_close_table();
        else if (!block.empty()) b.@@dw_close_list();
        block.clear();
    }

    void open_block(const std::string &kind, std::int64_t columns) {
        if (block == kind) return;
        end_block();
        if (kind == "row") b.@@dw_open_table(«columns»);
        else b.@@dw_open_list(«kind == "ordered"»);
        block = kind;
    }

    void line(const std::string &s) {
        std::size_t level = s.find_first_not_of('#');
        if (level == std::string::npos) level = s.size();
        if (level > 0 && level < s.size() && s[level] == ' ') {
            end_block();
            for (; sections >= static_cast<int>(level); sections--) b.@@dw_close_section();
            b.@@dw_open_section(«s.substr(level + 1)»);
            sections++;
            return;
        }
        if (s.rfind("- ", 0) == 0) {
            open_block("bullet", 0);
            inline_text(Holder::Item, s.substr(2));
            return;
        }
        std::size_t digits = s.find_first_not_of("0123456789");
        if (digits != std::string::npos && digits > 0 && s.compare(digits, 2, ". ") == 0) {
            open_block("ordered", 0);
            inline_text(Holder::Item, s.substr(digits + 2));
            return;
        }
        if (s.size() >= 4 && s.rfind("| ", 0) == 0 && s.compare(s.size() - 2, 2, " |") == 0) {
            std::vector<std::string> cells;
            std::string inner = s.substr(2, s.size() - 4);
            std::size_t from = 0;
            for (auto at = inner.find(" | "); at != std::string::npos; at = inner.find(" | ", from)) {
                cells.push_back(inner.substr(from, at - from));
                from = at + 3;
            }
            cells.push_back(inner.substr(from));
            open_block("row", static_cast<std::int64_t>(cells.size()));
            b.@@dw_open_row();
            for (const auto &c : cells) inline_text(Holder::Cell, c);
            b.@@dw_close_row();
            return;
        }
        auto eq = s.find('=');
        if (!s.empty() && s[0] == '@' && eq != std::string::npos) {
            b.@@dw_attr(«s.substr(1, eq - 1), s.substr(eq + 1)»);
            return;
        }
        end_block();
        inline_text(Holder::Para, s);
    }

    std::int64_t finish() {
        end_block();
        for (; sections > 0; sections--) b.@@dw_close_section();
        return b.@@dw_commit();
    }
};

// The kind of a library failure, as the output names it.
std::string kind(const docweave::Error &e) {
    if (dynamic_cast<const docweave::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const docweave::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const docweave::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const docweave::Nesting *>(&e)) return "nesting";
    if (dynamic_cast<const docweave::Broken *>(&e)) return "broken";
    return "busy";
}

void run() {
    auto client = docweave::connect();
    std::ostringstream out;
    std::string name;
    bool in_doc = false;
    std::vector<Import> imp;
    int n = 0;
    for (std::string s; std::getline(std::cin, s);) {
        n++;
        if (!in_doc) {
            name = s.substr(4);
            in_doc = true;
            imp.clear();
            try {
                imp.push_back(Import{client.@@dw_begin(«name»), 0, ""});
            } catch (const docweave::Error &e) {
                out << name << ": " << kind(e) << " at line " << n << "\n";
            }
        } else if (s == "end") {
            in_doc = false;
            if (imp.empty()) continue;
            try {
                out << name << ": " << imp[0].finish() << " nodes\n";
            } catch (const docweave::Error &e) {
                out << name << ": " << kind(e) << " at line " << n << "\n";
                imp[0].b.@@dw_abandon();
            }
        } else if (!imp.empty()) {
            try {
                imp[0].line(s);
            } catch (const docweave::Error &e) {
                out << name << ": " << kind(e) << " at line " << n << "\n";
                imp[0].b.@@dw_abandon();
                imp.clear();
            }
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
