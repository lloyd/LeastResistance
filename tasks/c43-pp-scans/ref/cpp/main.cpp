#include <algorithm>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "parcelpost.hpp"

static void run() {
    static const char *const order[] = {"created", "labeled", "in_transit", "out_for_delivery",
                                        "delivered", "held", "lost", "cancelled"};
    auto client = parcelpost::connect();
    std::ostringstream out;
    std::map<std::string, std::string> found, status;
    std::vector<std::string> touched;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (f.empty()) continue;
        const std::string &t = f[0];
        if (!found.count(t)) {
            try {
                found[t] = client.@@pp_find_tracking(«t»);
            } catch (const parcelpost::Invalid &) {
                found[t] = "invalid";
            } catch (const parcelpost::NotFound &) {
                found[t] = "unknown";
            }
        }
        const std::string p = found[t];
        if (p == "invalid" || p == "unknown") {
            out << t << " " << p << "\n";
            continue;
        }
        if (std::find(touched.begin(), touched.end(), p) == touched.end()) touched.push_back(p);
        try {
            std::string now;
            if (f[1] == "scan") {
                now = client.@@pp_scan(«p, f[2], f[3]»);
            } else if (f[1] == "hold") {
                client.@@pp_hold(«p, f[2]»);
                now = "held";
            } else {
                now = client.@@pp_release(«p»);
            }
            status[p] = now;
            out << t << " " << now << "\n";
        } catch (const parcelpost::Illegal &) {
            out << t << " rejected\n";
        } catch (const parcelpost::Invalid &) {
            out << t << " invalid\n";
        }
    }
    for (const auto &p : touched)
        if (!status.count(p)) status[p] = client.@@pp_parcel_status(«p»);
    out << "summary " << touched.size() << "\n";
    for (const char *s : order) {
        auto n = std::count_if(touched.begin(), touched.end(), [&](const std::string &p) { return status[p] == s; });
        if (n) out << "  " << s << " " << n << "\n";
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
