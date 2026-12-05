#include <algorithm>
#include <iostream>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "parcelpost.hpp"

static void run() {
    auto client = parcelpost::connect();
    std::ostringstream out;

    std::vector<std::pair<std::string, std::string>> offers;
    for (const auto &carrier : client.@@pp_list_carriers())
        if (client.@@pp_carrier_up(«carrier»))
            for (const auto &service : client.@@pp_list_services(«carrier»)) offers.emplace_back(carrier, service);

    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string p;
        if (!(in >> p)) continue;
        std::string status;
        try {
            status = client.@@pp_parcel_status(«p»);
        } catch (const parcelpost::Invalid &) {
            out << p << " invalid\n";
            continue;
        } catch (const parcelpost::NotFound &) {
            out << p << " unknown\n";
            continue;
        }
        if (status != "created") {
            out << p << " " << status << "\n";
            continue;
        }
        std::vector<std::tuple<std::int64_t, std::string, std::string>> quotes;
        bool routed = true;
        for (const auto &[carrier, service] : offers) {
            std::string q;
            try {
                q = client.@@pp_get_quote(«p, carrier, service»);
            } catch (const parcelpost::NotFound &) {
                continue;
            } catch (const parcelpost::Conflict &) {
                routed = false;
                break;
            }
            quotes.emplace_back(client.@@pp_quote_price(«q»), carrier, service);
        }
        if (!routed) {
            out << p << " no route\n";
            continue;
        }
        std::sort(quotes.begin(), quotes.end());
        out << p << " " << quotes.size() << " quotes\n";
        for (const auto &[price, carrier, service] : quotes) out << "  " << carrier << " " << service << " " << price << "\n";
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
