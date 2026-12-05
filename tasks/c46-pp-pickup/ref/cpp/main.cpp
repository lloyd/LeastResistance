#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "parcelpost.hpp"

using Line = std::vector<std::string>;

static const char *kind(const parcelpost::Error &e) {
    if (dynamic_cast<const parcelpost::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const parcelpost::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const parcelpost::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const parcelpost::Denied *>(&e)) return "denied";
    if (dynamic_cast<const parcelpost::BadAddress *>(&e)) return "bad_address";
    if (dynamic_cast<const parcelpost::Unavailable *>(&e)) return "unavailable";
    if (dynamic_cast<const parcelpost::Expired *>(&e)) return "expired";
    if (dynamic_cast<const parcelpost::Insufficient *>(&e)) return "insufficient";
    if (dynamic_cast<const parcelpost::Retryable *>(&e)) return "retryable";
    return "illegal";
}

// Calls f again after up to two retryable failures; the third is rethrown.
template <class F>
static auto retry(F f) {
    for (int attempt = 0;; attempt++) {
        try {
            return f();
        } catch (const parcelpost::Retryable &) {
            if (attempt == 2) throw;
        }
    }
}

static std::string buy(parcelpost::Client &client, const std::string &p, const std::string &carrier,
                       const std::string &service) {
    std::string q = client.@@pp_get_quote(«p, carrier, service»);
    for (int failures = 0;;) {
        try {
            return client.@@pp_buy_label(«q»);
        } catch (const parcelpost::Retryable &) {
            if (++failures == 3) throw;
        } catch (const parcelpost::Expired &) {
            q = client.@@pp_get_quote(«p, carrier, service»);
        }
    }
}

static void shipment(parcelpost::Client &client, std::ostream &out, int n, const Line &head, const std::vector<Line> &items) {
    const std::string &account = head[1], &origin = head[2];
    std::vector<std::string> parcels, labels;
    for (std::size_t k = 0; k < items.size(); k++) {
        const Line &it = items[k];
        try {
            std::string p = client.@@pp_create_parcel(«account, std::stoll(it[1]), std::stoll(it[2]), std::stoll(it[3]), std::stoll(it[4])»);
            parcels.push_back(p);
            client.@@pp_set_route(«p, origin, it[0]»);
            labels.push_back(buy(client, p, it[5], it[6]));
        } catch (const parcelpost::Error &e) {
            out << "shipment " << n << " failed at parcel " << k + 1 << ": " << kind(e) << "\n";
            std::set<std::string> stuck;
            for (std::size_t i = 0; i < labels.size(); i++) {
                try {
                    retry([&] { return client.@@pp_void_label(«labels[i]»); });
                } catch (const parcelpost::Retryable &) {
                    out << "  stuck " << labels[i] << "\n";
                    stuck.insert(parcels[i]);
                }
            }
            for (const auto &p : parcels)
                if (!stuck.count(p)) client.@@pp_cancel_parcel(«p»);
            return;
        }
    }
    std::string pickup;
    try {
        pickup = client.@@pp_create_pickup(«account, origin, std::stoll(head[3])»);
    } catch (const parcelpost::Error &e) {
        out << "shipment " << n << " not picked up: " << kind(e) << "\n";
    }
    if (!pickup.empty()) {
        for (const auto &p : parcels) client.@@pp_pickup_add(«pickup, p»);
        try {
            std::int64_t accepted = retry([&] { return client.@@pp_complete_pickup(«pickup»); });
            out << "shipment " << n << " picked up " << pickup << " " << accepted << "\n";
        } catch (const parcelpost::Retryable &) {
            client.@@pp_cancel_pickup(«pickup»);
            out << "shipment " << n << " not picked up: retryable\n";
        }
    }
    for (std::size_t i = 0; i < parcels.size(); i++) {
        std::string tracking = client.@@pp_label_tracking(«labels[i]»);
        out << "  " << parcels[i] << " " << tracking << " " << client.@@pp_label_price(«labels[i]») << "\n";
    }
}

static void run() {
    std::vector<Line> lines;
    for (std::string raw; std::getline(std::cin, raw);) {
        std::istringstream in(raw);
        Line f;
        for (std::string w; in >> w;) f.push_back(w);
        if (!f.empty()) lines.push_back(f);
    }
    auto client = parcelpost::connect();
    std::ostringstream out;
    for (std::size_t i = 0, n = 1; i < lines.size(); n++) {
        const Line &head = lines[i++];
        std::vector<Line> items;
        while (lines.at(i)[0] != "end") items.push_back(lines[i++]);
        i++;
        shipment(client, out, static_cast<int>(n), head, items);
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
