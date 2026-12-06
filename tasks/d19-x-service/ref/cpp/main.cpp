#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "cronicle.hpp"
#include "kvtape.hpp"
#include "quant.hpp"

constexpr std::int64_t kPage = 100;
constexpr std::int64_t kBookings = 20;
constexpr int kTries = 3;
constexpr std::int64_t kAhead = 100000;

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
    return "full";
}

static std::string kind(const cronicle::Error &e) {
    if (dynamic_cast<const cronicle::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const cronicle::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const cronicle::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const cronicle::Blocked *>(&e)) return "blocked";
    if (dynamic_cast<const cronicle::Outside *>(&e)) return "outside";
    return "refused";
}

static std::string kind(const kvtape::Error &e) {
    if (dynamic_cast<const kvtape::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const kvtape::NotFound *>(&e)) return "not_found";
    return "conflict";
}

// Ends a machine line with the kind of the failure.
struct Failed {
    std::string kind;
};

// Runs a register write, retrying busy; returns the kind it failed with for
// good, or nothing.
static std::optional<std::string> retried(const std::function<void()> &write) {
    for (int attempt = 1;; attempt++) {
        try {
            write();
            return std::nullopt;
        } catch (const quant::Busy &) {
            if (attempt == kTries) return "busy";
        } catch (const quant::Error &e) {
            return kind(e);
        }
    }
}

// A resource's bookings from now on, or why they could not be read.
struct Held {
    std::vector<cronicle::Booking> list;
    std::optional<std::string> failed;
};

class Fleet {
  public:
    explicit Fleet(std::string tape) : tape_(std::move(tape)) {}

    std::string run(const std::string &today, const std::vector<std::vector<std::string>> &rows) {
        try {
            try {
                tapes_.@@open(«tape_»);
            } catch (const kvtape::NotFound &) {
                tapes_.@@create(«tape_»);
            }
        } catch (const kvtape::Error &e) {
            out_ << "tape: " << kind(e) << "\n";
            return out_.str();
        }
        try {
            const cronicle::Date date = calendar_.@@cr_parse_date(«today»);
            now_ = calendar_.@@cr_day_number(«date») * 1000;
        } catch (const cronicle::Error &e) {
            out_ << "today: " << kind(e) << "\n";
            return out_.str();
        }
        for (const auto &f : rows) {
            std::string text;
            try {
                text = f[0] == "machine" ? machine(f) : retire(f[1]);
            } catch (const Failed &e) {
                text = e.kind;
            }
            out_ << f[1] << ": " << text << "\n";
        }
        if (tapes_.@@records(«tape_») > 2 * tapes_.@@size(«tape_»)) {
            out_ << "compacted " << tapes_.@@compact(«tape_») << "\n";
        }
        out_ << "checked " << checked_ << " due " << due_ << " booked " << booked_ << " adopted " << adopted_
             << " serviced " << serviced_ << " retired " << retired_ << "\n";
        return out_.str();
    }

  private:
    quant::Client meters_ = quant::connect();
    cronicle::Client calendar_ = cronicle::connect();
    kvtape::Client tapes_ = kvtape::connect();
    std::string tape_;
    std::int64_t now_ = 0;
    std::map<std::string, Held> held_;
    std::ostringstream out_;
    int checked_ = 0, due_ = 0, booked_ = 0, adopted_ = 0, serviced_ = 0, retired_ = 0;

    std::optional<std::int64_t> key(const std::string &name) {
        try {
            return tapes_.@@get(«tape_, name»);
        } catch (const kvtape::NotFound &) {
            return std::nullopt;
        } catch (const kvtape::Error &e) {
            throw Failed{kind(e)};
        }
    }

    Held &bookings(const std::string &resource) {
        auto it = held_.find(resource);
        if (it != held_.end()) return it->second;
        Held h;
        std::int64_t since = now_;
        try {
            for (;;) {
                auto page = calendar_.@@cr_bookings(«resource, since, now_ + kAhead, kBookings»);
                const bool full = static_cast<std::int64_t>(page.size()) == kBookings;
                if (!page.empty()) since = page.back().start + 1;
                h.list.insert(h.list.end(), page.begin(), page.end());
                if (!full) break;
            }
        } catch (const cronicle::Error &e) {
            h = Held{{}, kind(e)};
        }
        return held_[resource] = std::move(h);
    }

    // Adds one reading to the total; nothing when the reading is odd.
    std::optional<quant::Quantity> add_reading(const quant::Quantity &total, const quant::Quantity &reading) {
        try {
            return meters_.@@qu_add(«total, reading»);
        } catch (const quant::Overflow &) {
            return std::nullopt;
        } catch (const quant::Inexact &) {
            try {
                const quant::Quantity finer = meters_.@@qu_convert(«total, reading.unit, "exact"»);
                return meters_.@@qu_add(«finer, reading»);
            } catch (const quant::Inexact &) {
                return std::nullopt;
            } catch (const quant::Overflow &) {
                return std::nullopt;
            }
        }
    }

    // The sum of the readings from start on, and how many were odd.
    std::pair<quant::Quantity, int> usage(const std::string &series, std::int64_t start, const std::string &unit) {
        quant::Quantity total(0, unit);
        int odd = 0;
        for (;;) {
            std::vector<quant::Quantity> page;
            try {
                page = meters_.@@qu_readings(«series, start, kPage»);
            } catch (const quant::NotFound &) {
                return {total, odd};
            }
            for (const auto &reading : page) {
                if (auto sum = add_reading(total, reading))
                    total = *sum;
                else
                    odd++;
            }
            if (static_cast<std::int64_t>(page.size()) < kPage) return {total, odd};
            start += static_cast<std::int64_t>(page.size());
        }
    }

    std::int64_t mark_serviced(const std::string &name, const std::string &series) {
        std::int64_t length = 0;
        try {
            length = meters_.@@qu_series_length(«series»);
        } catch (const quant::NotFound &) {
            length = 0;
        }
        tapes_.@@put(«tape_, "from:" + name, length»);
        tapes_.@@remove(«tape_, "job:" + name»);
        return length;
    }

    std::string book(const std::string &name, const std::string &resource, std::int64_t length) {
        Held &h = bookings(resource);
        if (h.failed) return "unbooked " + *h.failed;
        for (const auto &b : h.list) {
            if (b.who == name) {
                tapes_.@@put(«tape_, "job:" + name, b.id»);
                adopted_++;
                return "adopted " + std::to_string(b.id);
            }
        }
        std::int64_t start = 0;
        try {
            start = calendar_.@@cr_first_fit(«resource, now_, length»);
        } catch (const cronicle::NotFound &) {
            return "unbooked full";
        } catch (const cronicle::Error &e) {
            return "unbooked " + kind(e);
        }
        const std::int64_t stop = start + length;
        std::int64_t id = 0;
        for (int attempt = 1;; attempt++) {
            try {
                id = calendar_.@@cr_book(«resource, start, stop, name»);
                break;
            } catch (const cronicle::Refused &) {
                if (attempt == kTries) return "unbooked refused";
            } catch (const cronicle::Error &e) {
                return "unbooked " + kind(e);
            }
        }
        h.list.push_back(cronicle::Booking{id, resource, start, stop, name});
        tapes_.@@put(«tape_, "job:" + name, id»);
        booked_++;
        return "booked " + std::to_string(id);
    }

    std::string machine(const std::vector<std::string> &f) {
        const std::string &name = f[1], &series = f[2], &resource = f[3], &unit = f[5];
        const std::int64_t amount = std::stoll(f[4]), length = std::stoll(f[6]);
        quant::Quantity interval;
        try {
            interval = meters_.@@qu_make(«amount, unit»);
        } catch (const quant::Error &e) {
            throw Failed{kind(e)};
        }
        std::int64_t start = key("from:" + name).value_or(0);
        std::optional<std::int64_t> job = key("job:" + name);
        if (job) {
            std::optional<cronicle::Booking> booking;
            try {
                booking = calendar_.@@cr_booking(«*job»);
            } catch (const cronicle::NotFound &) {
                tapes_.@@remove(«tape_, "job:" + name»);
                job.reset();
            }
            if (booking && booking->stop <= now_) {
                start = mark_serviced(name, series);
                out_ << name << ": serviced " << *job << "\n";
                serviced_++;
                job.reset();
            }
        }
        quant::Quantity total;
        int odd = 0;
        try {
            std::tie(total, odd) = usage(series, start, interval.unit);
        } catch (const quant::Error &e) {
            throw Failed{kind(e)};
        }
        const bool due = meters_.@@qu_compare(«total, interval») >= 0;
        const std::string reg = "use_" + name;
        const auto unsaved = retried([&] { meters_.@@qu_store(«reg, total»); });
        std::string status;
        if (job) {
            status = "waiting " + std::to_string(*job);
        } else if (!due) {
            status = "ok";
        } else {
            due_++;
            status = book(name, resource, length);
        }
        checked_++;
        std::string text = status + " " + std::to_string(total.amount) + " " + total.unit + " of " +
                           std::to_string(interval.amount) + " " + interval.unit;
        if (odd > 0) text += " odd " + std::to_string(odd);
        if (unsaved) text += " unsaved " + *unsaved;
        return text;
    }

    bool cancelled(std::int64_t id) {
        try {
            calendar_.@@cr_cancel(«id»);
            return true;
        } catch (const cronicle::NotFound &) {
            return false;
        }
    }

    // Removes a key from the tape if it is live.
    void forget(const std::string &name) {
        try {
            tapes_.@@remove(«tape_, name»);
        } catch (const kvtape::NotFound &) {
            return;
        }
    }

    std::string retire(const std::string &name) {
        const std::optional<std::int64_t> job = key("job:" + name);
        std::string text = "retired";
        if (job) {
            if (cancelled(*job)) text += " cancelled " + std::to_string(*job);
            for (auto &[resource, h] : held_) std::erase_if(h.list, [&](const auto &b) { return b.id == *job; });
            tapes_.@@remove(«tape_, "job:" + name»);
        }
        forget("from:" + name);
        const std::string reg = "use_" + name;
        const auto unsaved = retried([&] {
            try {
                meters_.@@qu_clear(«reg»);
            } catch (const quant::NotFound &) {
                return;
            }
        });
        if (unsaved) text += " unsaved " + *unsaved;
        retired_++;
        return text;
    }
};

int main() {
    try {
        std::vector<std::vector<std::string>> rows;
        std::string line;
        while (std::getline(std::cin, line)) {
            std::istringstream in(line);
            std::vector<std::string> f;
            std::string w;
            while (in >> w) f.push_back(w);
            if (!f.empty()) rows.push_back(f);
        }
        Fleet fleet(rows[0][1]);
        std::cout << fleet.run(rows[1][1], {rows.begin() + 2, rows.end()});
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
