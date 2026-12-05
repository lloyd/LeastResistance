#include <iostream>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "cronicle.hpp"

using Words = std::vector<std::string>;
// A finished step: the start a moved booking had, or none for a new booking.
using Done = std::pair<std::int64_t, std::optional<std::int64_t>>;

static constexpr long ATTEMPTS = 3;

template <typename Op>
static auto write(Op op, long tries) {
    for (long k = 1;; k++) {
        try {
            return op();
        } catch (const cronicle::Refused &) {
            if (k == tries) throw;
        }
    }
}

static std::string step(cronicle::Client &client, const Words &f, std::vector<Done> &log) {
    auto d = client.@@cr_parse_date(«f[2]»);
    auto t = client.@@cr_parse_time(«f[3]»);
    std::int64_t start = client.@@cr_stamp(«d, t»);
    if (f[0] == "book") {
        const std::string &res = f[1], &who = f[5];
        std::int64_t stop = start + std::stoll(f[4]);
        std::int64_t id = write([&] { return client.@@cr_book(«res, start, stop, who»); }, ATTEMPTS);
        log.emplace_back(id, std::nullopt);
        return "#" + std::to_string(id);
    }
    std::int64_t id = std::stoll(f[1]);
    std::int64_t old = client.@@cr_booking(«id»).start;
    write([&] { client.@@cr_move(«id, start»); }, ATTEMPTS);
    log.emplace_back(id, old);
    return "~" + std::to_string(id);
}

static void undo(cronicle::Client &client, const std::vector<Done> &log) {
    for (auto it = log.rbegin(); it != log.rend(); ++it) {
        const std::int64_t id = it->first;
        const std::optional<std::int64_t> was = it->second;
        if (!was.has_value()) {
            client.@@cr_cancel(«id»);
            continue;
        }
        const std::int64_t old = *was;
        write([&] { client.@@cr_move(«id, old»); }, std::numeric_limits<long>::max());
    }
}

static std::string batch(cronicle::Client &client, int n, const std::vector<Words> &steps) {
    std::vector<Done> log;
    std::string words;
    for (std::size_t k = 0; k < steps.size(); k++) {
        std::string reason;
        try {
            words += " " + step(client, steps[k], log);
            continue;
        } catch (const cronicle::Invalid &) {
            reason = "invalid";
        } catch (const cronicle::NotFound &) {
            reason = "missing";
        } catch (const cronicle::Blocked &) {
            reason = "blocked";
        } catch (const cronicle::Conflict &) {
            reason = "taken";
        } catch (const cronicle::Refused &) {
            reason = "refused";
        }
        undo(client, log);
        return "batch " + std::to_string(n) + " failed at step " + std::to_string(k + 1) + ": " + reason;
    }
    return "batch " + std::to_string(n) + " ok:" + words;
}

static void run() {
    auto client = cronicle::connect();
    std::ostringstream out;
    std::optional<std::vector<Words>> steps;
    int n = 0;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        Words f;
        for (std::string w; in >> w;) f.push_back(w);
        if (f == Words{"batch"}) {
            steps.emplace();
        } else if (f == Words{"end"} && steps) {
            out << batch(client, ++n, *steps) << "\n";
            steps.reset();
        } else if (steps && !f.empty()) {
            steps->push_back(f);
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
