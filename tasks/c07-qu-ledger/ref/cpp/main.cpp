#include <iostream>
#include <sstream>
#include <string>
#include <typeinfo>
#include <vector>

#include "quant.hpp"

static std::string kind(const quant::Error &e) {
    if (dynamic_cast<const quant::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const quant::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const quant::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const quant::Denied *>(&e)) return "denied";
    if (dynamic_cast<const quant::Busy *>(&e)) return "busy";
    if (dynamic_cast<const quant::Mismatch *>(&e)) return "mismatch";
    if (dynamic_cast<const quant::Inexact *>(&e)) return "inexact";
    if (dynamic_cast<const quant::Insufficient *>(&e)) return "insufficient";
    if (dynamic_cast<const quant::Overflow *>(&e)) return "overflow";
    if (dynamic_cast<const quant::Full *>(&e)) return "full";
    throw std::bad_cast();
}

static std::string fmt(const quant::Quantity &q) { return std::to_string(q.amount) + " " + q.unit; }

static std::string total(quant::Client &client, const std::string &unit) {
    auto acc = client.@@qu_make(«0, unit»);
    int n = 0;
    std::string after;
    for (;;) {
        auto page = client.@@qu_registers(«"", after, 100»);
        for (const auto &reg : page) {
            auto q = client.@@qu_load(«reg»);
            quant::Quantity v;
            try {
                v = client.@@qu_convert(«q, unit, "nearest"»);
            } catch (const quant::Mismatch &) {
                continue;
            }
            acc = client.@@qu_add(«acc, v»);
            n++;
        }
        if (page.size() < 100) break;
        after = page.back();
    }
    return "total " + fmt(acc) + " over " + std::to_string(n) + " registers";
}

static std::string run_command(quant::Client &client, const std::vector<std::string> &f) {
    const std::string &cmd = f[0];
    const std::string a = f.size() > 1 ? f[1] : "";
    if (cmd == "set" || cmd == "add" || cmd == "sub") {
        auto q = client.@@qu_parse(«f[2] + " " + f[3]»);
        if (cmd == "set") {
            client.@@qu_store(«a, q»);
            return a + " = " + fmt(q);
        }
        if (cmd == "sub") return a + " = " + fmt(client.@@qu_withdraw(«a, q»));
        try {
            return a + " = " + fmt(client.@@qu_deposit(«a, q»));
        } catch (const quant::NotFound &) {
            client.@@qu_store(«a, q»);
            return a + " = " + fmt(q);
        }
    }
    if (cmd == "in") return a + " = " + fmt(client.@@qu_rebase(«a, f[2], f[3]»));
    if (cmd == "scale") {
        auto q = client.@@qu_scale(«client.@@qu_load(«a»), std::stoll(f[2]), std::stoll(f[3]), f[4]»);
        client.@@qu_store(«a, q»);
        return a + " = " + fmt(q);
    }
    if (cmd == "drop") {
        client.@@qu_clear(«a»);
        return a + " dropped";
    }
    if (cmd == "seal") {
        client.@@qu_seal(«a»);
        return a + " sealed";
    }
    if (cmd == "unseal") {
        client.@@qu_unseal(«a»);
        return a + " unsealed";
    }
    if (cmd == "unit") {
        client.@@qu_define_unit(«a, f[4], std::stoll(f[2]), std::stoll(f[3])»);
        auto [num, den] = client.@@qu_factor(«a»);
        auto base = client.@@qu_base_unit(«client.@@qu_dimension_of(«a»)»);
        return a + " = " + std::to_string(num) + "/" + std::to_string(den) + " " + base;
    }
    if (cmd == "dim") {
        client.@@qu_define_dimension(«a, f[2]»);
        return a + " base " + f[2];
    }
    if (cmd == "forget") {
        client.@@qu_remove_unit(«a»);
        return a + " forgotten";
    }
    if (cmd == "total") return total(client, a);
    std::string text;
    for (const auto &d : client.@@qu_dimensions()) {
        if (!text.empty()) text += "\n";
        auto base = client.@@qu_base_unit(«d»);
        text += d + " " + base + " " + std::to_string(client.@@qu_units(«d»).size());
    }
    return text;
}

static void run() {
    auto client = quant::connect();
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::vector<std::string> f;
        std::istringstream in(line);
        for (std::string w; std::getline(in, w, ' ');) f.push_back(w);
        try {
            out << run_command(client, f) << "\n";
        } catch (const quant::Error &e) {
            out << kind(e) << "\n";
        }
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
