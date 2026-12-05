#include <iostream>
#include <sstream>
#include <string>

#include "parcelpost.hpp"

static void run() {
    auto client = parcelpost::connect();
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string t;
        if (!(in >> t)) continue;
        std::string p;
        try {
            p = client.@@pp_find_tracking(«t»);
        } catch (const parcelpost::Invalid &) {
            out << t << " invalid\n";
            continue;
        } catch (const parcelpost::NotFound &) {
            out << t << " unknown\n";
            continue;
        }
        std::string status = client.@@pp_parcel_status(«p»);
        out << t << " " << p << " " << status;
        if (status == "held") out << " " << client.@@pp_hold_reason(«p»);
        out << "\n";
        std::int64_t n = 0;
        for (;;) {
            auto page = client.@@pp_history(«p, n, 20»);
            for (const auto &[code, place] : page) out << "  " << ++n << " " << code << " " << place << "\n";
            if (page.size() < 20) break;
        }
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
