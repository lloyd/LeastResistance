#include <cstdint>
#include <cstdio>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "kvtape.hpp"
#include "pulse.hpp"

const std::string kUpto = "upto";
constexpr std::int64_t kPage = 100;

static std::string kind(const pulse::Error &e) {
    if (dynamic_cast<const pulse::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const pulse::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const pulse::Conflict *>(&e)) return "conflict";
    return "retryable";
}

static std::string kind(const kvtape::Error &e) {
    if (dynamic_cast<const kvtape::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const kvtape::NotFound *>(&e)) return "not_found";
    return "conflict";
}

static std::string event_key(std::int64_t id) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "e:%010lld", static_cast<long long>(id));
    return buf;
}

// Repeats f while it fails with retryable.
template <class F>
static std::int64_t retried(F f) {
    for (;;) {
        try {
            return f();
        } catch (const pulse::Retryable &) {
            continue;
        }
    }
}

class Archiver {
  public:
    explicit Archiver(std::size_t batch_size) : batch_size_(batch_size) {}

    pulse::Client &events() { return events_; }

    // The text after "SUB: " and how many events were written.
    std::pair<std::string, std::int64_t> drain(std::int64_t sub, const std::string &tape) {
        if (auto failed = prepare(sub, tape)) return {*failed, 0};
        if (!events_.@@pu_dead_letters(«sub, 0, 1»).empty()) retried([&] { return events_.@@pu_redrive(«sub»); });
        std::int64_t watermark = 0;
        try {
            watermark = tapes_.@@get(«tape, kUpto»);
        } catch (const kvtape::NotFound &) {
            watermark = 0;
        }
        const std::int64_t dropped = drop_tail(tape, watermark);
        std::vector<pulse::Event> fresh;
        bool old = false;
        for (const auto &e : pending_events(sub)) {
            if (e.id <= watermark)
                old = true;
            else
                fresh.push_back(e);
        }
        std::int64_t acked = 0;
        if (old) acked += events_.@@pu_ack(«sub, watermark»);
        for (std::size_t i = 0; i < fresh.size(); i += batch_size_) {
            const std::size_t last = std::min(i + batch_size_, fresh.size());
            for (std::size_t j = i; j < last; j++) tapes_.@@put(«tape, event_key(fresh[j].id), fresh[j].value»);
            watermark = fresh[last - 1].id;
            tapes_.@@put(«tape, kUpto, watermark»);
            acked += events_.@@pu_ack(«sub, watermark»);
        }
        const auto wrote = static_cast<std::int64_t>(fresh.size());
        return {"dropped " + std::to_string(dropped) + " wrote " + std::to_string(wrote) + " acked " +
                    std::to_string(acked) + " at " + std::to_string(watermark),
                wrote};
    }

  private:
    // Attaches the subscription and makes sure the tape exists; the kind of
    // failure otherwise.
    std::optional<std::string> prepare(std::int64_t sub, const std::string &tape) {
        try {
            events_.@@pu_attach(«sub, [](const pulse::Event &) { return true; }»);
        } catch (const pulse::Error &e) {
            return kind(e);
        }
        try {
            try {
                tapes_.@@open(«tape»);
            } catch (const kvtape::NotFound &) {
                tapes_.@@create(«tape»);
            }
        } catch (const kvtape::Error &e) {
            return kind(e);
        }
        return std::nullopt;
    }

    // Removes the event puts after the watermark; returns how many.
    std::int64_t drop_tail(const std::string &tape, std::int64_t watermark) {
        std::int64_t tail = 0;
        std::string after = event_key(watermark);
        for (;;) {
            const auto got = tapes_.@@scan(«tape, "e:", after, kPage»);
            tail += static_cast<std::int64_t>(got.size());
            if (static_cast<std::int64_t>(got.size()) < kPage) break;
            after = got.back().first;
        }
        if (tail > 0) {
            const std::int64_t end = tapes_.@@records(«tape») - tail;
            tapes_.@@rewind(«tape, end»);
        }
        return tail;
    }

    std::vector<pulse::Event> pending_events(std::int64_t sub) {
        std::vector<pulse::Event> items;
        std::int64_t after = 0;
        for (;;) {
            const auto got = events_.@@pu_pending(«sub, after, kPage»);
            items.insert(items.end(), got.begin(), got.end());
            if (static_cast<std::int64_t>(got.size()) < kPage) return items;
            after = got.back().id;
        }
    }

    pulse::Client events_ = pulse::connect();
    kvtape::Client tapes_ = kvtape::connect();
    std::size_t batch_size_;
};

static void run() {
    std::vector<std::vector<std::string>> lines;
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (!f.empty()) lines.push_back(f);
    }
    Archiver a(static_cast<std::size_t>(std::stoll(lines[0][1])));
    const std::string source = lines[1][1];
    std::ostringstream out;
    std::int64_t total = 0;
    for (std::size_t i = 2; i < lines.size(); i++) {
        const auto drained = a.drain(std::stoll(lines[i][1]), lines[i][2]);
        const std::int64_t wrote = drained.second;
        out << lines[i][1] << ": " << drained.first << "\n";
        total += wrote;
        if (wrote == 0) continue;
        try {
            const std::int64_t id = retried([&] { return a.events().@@pu_publish(«source, wrote»); });
            out << "notified " << id << "\n";
        } catch (const pulse::Error &e) {
            out << "notify " << kind(e) << "\n";
        }
    }
    out << "archived " << total << "\n";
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
