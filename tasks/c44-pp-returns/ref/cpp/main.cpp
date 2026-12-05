#include <algorithm>
#include <iostream>
#include <sstream>
#include <string>

#include "parcelpost.hpp"

static std::string refund(parcelpost::Client &client, const std::string &p) {
    std::string label = client.@@pp_parcel_label(«p»);
    try {
        return std::to_string(client.@@pp_void_label(«label»));
    } catch (const parcelpost::Conflict &) {
        return "in use";
    }
}

static std::string ship_return(parcelpost::Client &client, const std::string &p) {
    std::string r;
    try {
        r = client.@@pp_create_return(«p»);
    } catch (const parcelpost::Conflict &) {
        return "not returnable";
    }
    std::string old = client.@@pp_parcel_label(«p»);
    auto [carrier, service] = client.@@pp_label_carrier(«old»);
    std::string label, why;
    try {
        std::string q = client.@@pp_get_quote(«r, carrier, service»);
        label = client.@@pp_buy_label(«q»);
    } catch (const parcelpost::Unavailable &) {
        why = "carrier down";
    } catch (const parcelpost::NotFound &) {
        why = "no service";
    } catch (const parcelpost::Insufficient &) {
        why = "insufficient funds";
    }
    if (!why.empty()) {
        client.@@pp_cancel_parcel(«r»);
        return "failed " + why;
    }
    std::ostringstream s;
    s << r << " " << client.@@pp_label_tracking(«label») << " " << client.@@pp_label_price(«label»);
    return s.str();
}

static void statement(parcelpost::Client &client, const std::string &account, std::ostream &out) {
    std::int64_t n = 0;
    try {
        n = client.@@pp_ledger_size(«account»);
    } catch (const parcelpost::Invalid &) {
        out << "statement " << account << " invalid\n";
        return;
    } catch (const parcelpost::NotFound &) {
        out << "statement " << account << " unknown\n";
        return;
    }
    std::vector<std::pair<std::int64_t, std::string>> entries;
    if (n > 0) entries = client.@@pp_ledger(«account, std::max<std::int64_t>(0, n - 5), 5»);
    out << "statement " << account << " " << client.@@pp_balance(«account») << "\n";
    for (const auto &[amount, memo] : entries) out << "  " << amount << " " << memo << "\n";
}

static void run() {
    auto client = parcelpost::connect();
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string cmd, arg;
        if (!(in >> cmd >> arg)) continue;
        if (cmd == "statement") {
            statement(client, arg, out);
            continue;
        }
        std::string p, result;
        try {
            p = client.@@pp_find_tracking(«arg»);
        } catch (const parcelpost::Invalid &) {
            result = "invalid";
        } catch (const parcelpost::NotFound &) {
            result = "unknown";
        }
        if (result.empty()) result = cmd == "refund" ? refund(client, p) : ship_return(client, p);
        out << cmd << " " << arg << " " << result << "\n";
    }
    std::cout << out.str();
}

int main() {
    try {
        run();
    } catch (const parcelpost::Error &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
