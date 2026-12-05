#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "parcelpost.hpp"

static std::string order(parcelpost::Client &client, const std::string &account,
                         const std::map<std::string, std::string> &keys, const std::vector<std::string> &f) {
    if (!keys.count(f[1]) || !keys.count(f[2])) return "unknown address";
    const std::string &from = keys.at(f[1]), &to = keys.at(f[2]);
    std::int64_t weight = std::stoll(f[3]), length = std::stoll(f[4]), width = std::stoll(f[5]), height = std::stoll(f[6]);
    const std::string &carrier = f[7], &service = f[8];
    std::string p;
    try {
        p = client.@@pp_create_parcel(«account, weight, length, width, height»);
    } catch (const parcelpost::Invalid &) {
        return "invalid parcel";
    }
    std::string label;
    try {
        client.@@pp_set_route(«p, from, to»);
        std::string q = client.@@pp_get_quote(«p, carrier, service»);
        label = client.@@pp_buy_label(«q»);
    } catch (const parcelpost::Error &e) {
        client.@@pp_cancel_parcel(«p»);
        if (dynamic_cast<const parcelpost::BadAddress *>(&e)) return "bad route";
        if (dynamic_cast<const parcelpost::Unavailable *>(&e)) return "carrier down";
        if (dynamic_cast<const parcelpost::Insufficient *>(&e)) return "insufficient funds";
        return "no service";
    }
    std::ostringstream s;
    s << p << " " << client.@@pp_label_tracking(«label») << " " << client.@@pp_label_price(«label»);
    return s.str();
}

static void run() {
    std::vector<std::vector<std::string>> lines;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (!f.empty()) lines.push_back(f);
    }
    const std::string account = lines.at(0).at(1);
    auto client = parcelpost::connect();
    std::ostringstream out;
    try {
        if (client.@@pp_account_status(«account») == "closed") {
            std::cout << account << " closed\n";
            return;
        }
    } catch (const parcelpost::NotFound &) {
        client.@@pp_open_account(«account»);
        out << "opened " << account << "\n";
    }
    std::map<std::string, std::string> keys;
    int orders = 0;
    for (std::size_t i = 1; i < lines.size(); i++) {
        const auto &f = lines[i];
        if (f[0] == "deposit") {
            try {
                std::int64_t balance = client.@@pp_deposit(«account, std::stoll(f[1])»);
                out << "balance " << balance << "\n";
            } catch (const parcelpost::Invalid &) {
                out << "invalid amount\n";
            }
        } else if (f[0] == "address") {
            keys.erase(f[1]);
            try {
                keys[f[1]] = client.@@pp_add_address(«account, f[2], f[3], f[4]»);
                out << f[1] << " " << keys[f[1]] << "\n";
            } catch (const parcelpost::BadAddress &) {
                out << f[1] << " bad address\n";
            }
        } else if (f[0] == "order") {
            orders++;
            out << "order " << orders << ": " << order(client, account, keys, f) << "\n";
        }
    }
    out << "balance " << client.@@pp_balance(«account») << "\n";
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
