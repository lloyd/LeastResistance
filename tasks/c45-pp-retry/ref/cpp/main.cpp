#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "parcelpost.hpp"

static std::string buy(parcelpost::Client &client, const std::string &p, const std::string &service,
                       const std::vector<std::string> &carriers) {
    for (const auto &carrier : carriers) {
        std::string q;
        try {
            q = client.@@pp_get_quote(«p, carrier, service»);
        } catch (const parcelpost::Unavailable &) {
            continue;
        } catch (const parcelpost::NotFound &) {
            continue;
        } catch (const parcelpost::Invalid &) {
            continue;
        } catch (const parcelpost::Conflict &) {
            return "not ready";
        }
        for (int failures = 0; failures < 3;) {
            std::string label;
            try {
                label = client.@@pp_buy_label(«q»);
            } catch (const parcelpost::Retryable &) {
                failures++;
                continue;
            } catch (const parcelpost::Expired &) {
                q = client.@@pp_get_quote(«p, carrier, service»);
                continue;
            } catch (const parcelpost::Insufficient &) {
                return "insufficient funds";
            }
            std::ostringstream s;
            s << client.@@pp_label_tracking(«label») << " " << client.@@pp_label_price(«label»);
            return s.str();
        }
    }
    return "failed";
}

static void run() {
    auto client = parcelpost::connect();
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (f.size() < 2) continue;
        std::string result = buy(client, f[0], f[1], std::vector<std::string>(f.begin() + 2, f.end()));
        out << f[0] << " " << result << "\n";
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
