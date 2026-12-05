#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "docweave.hpp"

namespace {

std::string kind(const docweave::Error &e) {
    if (dynamic_cast<const docweave::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const docweave::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const docweave::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const docweave::Nesting *>(&e)) return "nesting";
    if (dynamic_cast<const docweave::Broken *>(&e)) return "broken";
    return "busy";
}

bool starts(const std::string &s, const std::string &prefix) { return s.compare(0, prefix.size(), prefix) == 0; }

void steps(docweave::Builder &b, const std::vector<std::string> &body) {
    bool section = false, listing = false;
    for (const auto &line : body) {
        auto eq = line.find('=');
        if (starts(line, "- ")) {
            if (!listing) b.@@dw_open_list(«false»);
            listing = true;
            b.@@dw_item(«line.substr(2)»);
            continue;
        }
        if (starts(line, "@") && eq != std::string::npos) {
            b.@@dw_attr(«line.substr(1, eq - 1), line.substr(eq + 1)»);
            continue;
        }
        if (listing) b.@@dw_close_list();
        listing = false;
        if (starts(line, "# ")) {
            if (section) b.@@dw_close_section();
            b.@@dw_open_section(«line.substr(2)»);
            section = true;
        } else {
            b.@@dw_para(«line»);
        }
    }
    if (listing) b.@@dw_close_list();
    if (section) b.@@dw_close_section();
}

std::string make(docweave::Client &client, const std::string &name, const std::vector<std::string> &body) {
    std::string last;
    for (int attempt = 1; attempt <= 3; attempt++) {
        try {
            auto made = client.@@dw_build(«name, [&](docweave::Builder &b) { steps(b, body); }»);
            return name + ": " + std::to_string(made) + " nodes, attempt " + std::to_string(attempt);
        } catch (const docweave::Error &e) {
            last = kind(e);
            if (last != "broken" && last != "busy") return name + ": " + last;
        }
    }
    return name + ": gave up (" + last + ")";
}

void run() {
    auto client = docweave::connect();
    std::ostringstream out;
    std::string op, name;
    std::vector<std::string> body;
    bool open = false;
    for (std::string line; std::getline(std::cin, line);) {
        if (!open) {
            auto sp = line.find(' ');
            op = line.substr(0, sp);
            name = line.substr(sp + 1);
            body.clear();
            open = true;
            continue;
        }
        if (line != "end") {
            body.push_back(line);
            continue;
        }
        open = false;
        if (op == "redo") {
            try {
                if (client.@@dw_exists(«name»)) client.@@dw_drop(«name»);
            } catch (const docweave::Error &e) {
                out << name << ": " << kind(e) << "\n";
                continue;
            }
        }
        out << make(client, name, body) << "\n";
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
