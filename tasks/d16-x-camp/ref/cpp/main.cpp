#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "cronicle.hpp"
#include "ledger.hpp"
#include "liftlog.hpp"

constexpr std::int64_t kPage = 50;
constexpr std::size_t kBatch = 50;
constexpr std::int64_t kBookings = 20;
constexpr int kTries = 3;
const std::string kIncome = "income:camp";

static std::string kind(const ledger::Error &e) {
    if (dynamic_cast<const ledger::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const ledger::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const ledger::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const ledger::Unbalanced *>(&e)) return "unbalanced";
    if (dynamic_cast<const ledger::Closed *>(&e)) return "closed";
    return "retryable";
}

static std::string kind(const cronicle::Error &e) {
    if (dynamic_cast<const cronicle::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const cronicle::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const cronicle::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const cronicle::Blocked *>(&e)) return "blocked";
    if (dynamic_cast<const cronicle::Outside *>(&e)) return "outside";
    return "refused";
}

static std::string kind(const liftlog::Error &e) {
    if (dynamic_cast<const liftlog::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const liftlog::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const liftlog::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const liftlog::Denied *>(&e)) return "denied";
    if (dynamic_cast<const liftlog::Unauthorized *>(&e)) return "unauthorized";
    if (dynamic_cast<const liftlog::Expired *>(&e)) return "expired";
    if (dynamic_cast<const liftlog::RateLimited *>(&e)) return "rate_limited";
    if (dynamic_cast<const liftlog::Retryable *>(&e)) return "retryable";
    return "failed";
}

// Makes liftlog calls with a token, riding out the rate limit and expired tokens.
class Session {
  public:
    Session(liftlog::Client &client, std::string handle, std::string password)
        : client_(client), handle_(std::move(handle)), password_(std::move(password)),
          token_(client.@@ll_login(«handle_, password_»)) {}

    template <class F>
    auto call(F f) {
        for (;;) {
            try {
                return f(token_);
            } catch (const liftlog::RateLimited &) {
                pause();
            } catch (const liftlog::Expired &) {
                relogin();
            }
        }
    }

    // Every item of a paged list; read gets one page from a token and a cursor.
    template <class T, class F>
    std::vector<T> every(F read) {
        std::vector<T> items;
        std::string cursor;
        do {
            auto [page, next] = call([&](const std::string &token) { return read(token, cursor); });
            items.insert(items.end(), page.begin(), page.end());
            cursor = next;
        } while (!cursor.empty());
        return items;
    }

  private:
    void relogin() { token_ = client_.@@ll_login(«handle_, password_»); }

    // Waits out the rate limit's window. Neither call here is metered.
    void pause() {
        std::int64_t ticks = 0;
        for (;;) {
            try {
                ticks = client_.@@ll_retry_after(«token_»);
                break;
            } catch (const liftlog::Expired &) {
                relogin();
            }
        }
        while (ticks > 0) {
            try {
                client_.@@ll_wait(«token_, ticks»);
                return;
            } catch (const liftlog::Expired &) {
                relogin();
            }
        }
    }

    liftlog::Client &client_;
    std::string handle_, password_, token_;
};

struct Track {
    std::string resource;
    std::int64_t sessions = 0, fee = 0;
    bool read = false;
    std::vector<cronicle::Booking> held;
    std::string failure;
};

// One of an athlete's sessions: a booking's id and start.
struct Slot {
    std::int64_t id, start;
};

using Config = std::map<std::string, std::vector<std::string>>;

class Camp {
  public:
    explicit Camp(Config cfg) : cfg_(std::move(cfg)) {
        name_ = cfg_["camp"][0];
        date_ = std::stoll(cfg_["camp"][1]);
        currency_ = cfg_["camp"][2];
        days_ = std::stoll(cfg_["days"][0]);
        length_ = std::stoll(cfg_["length"][0]);
        threshold_ = std::stoll(cfg_["cutoff"][1]);
        for (const char *level : {"heavy", "light"}) {
            const auto &t = cfg_[level];
            tracks_[level] = Track{t[0], std::stoll(t[1]), std::stoll(t[2]), false, {}, ""};
        }
    }

    // Logs in and resolves the club, the lift and the first day; the line to
    // print when one of them fails.
    std::optional<std::string> setup() {
        try {
            s_.emplace(site_, cfg_["coach"][0], cfg_["coach"][1]);
        } catch (const liftlog::Error &e) {
            return "coach: " + kind(e);
        }
        Session &s = *s_;
        const std::int64_t me = s.call([&](const std::string &t) { return site_.@@ll_whoami(«t»); });
        liftlog::Club club;
        try {
            club = s.call([&](const std::string &t) { return site_.@@ll_club_find(«t, cfg_["club"][0]»); });
        } catch (const liftlog::Error &e) {
            return "club: " + kind(e);
        }
        try {
            exercise_ = s.call([&](const std::string &t) { return site_.@@ll_exercise_find(«t, cfg_["cutoff"][0]»); }).id;
        } catch (const liftlog::Error &e) {
            return "lift: " + kind(e);
        }
        try {
            const cronicle::Date first = cal_.@@cr_parse_date(«cfg_["start"][0]»);
            first_ = cal_.@@cr_day_number(«first»);
        } catch (const cronicle::Error &e) {
            return "start: " + kind(e);
        }
        const auto members = s.every<liftlog::Member>(
            [&](const std::string &t, const std::string &cursor) { return site_.@@ll_club_members(«t, club.id, cursor, kPage»); });
        std::vector<std::int64_t> ids;
        for (const auto &m : members)
            if (m.athlete != me) ids.push_back(m.athlete);
        for (std::size_t i = 0; i < ids.size(); i += kBatch) {
            const std::vector<std::int64_t> chunk(ids.begin() + i, ids.begin() + std::min(ids.size(), i + kBatch));
            auto got = s.call([&](const std::string &t) { return site_.@@ll_athletes_get_many(«t, chunk»); });
            attendees_.insert(attendees_.end(), got.begin(), got.end());
        }
        return std::nullopt;
    }

    const std::vector<liftlog::Athlete> &attendees() const { return attendees_; }

    std::string athlete(const liftlog::Athlete &a) {
        const std::string key = "camp:" + name_ + ":" + a.handle;
        if (auto done = billed(key)) return *done;
        std::string level;
        try {
            const auto record = s_->call([&](const std::string &t) { return site_.@@ll_record_find(«t, a.id, exercise_»); });
            level = record.grams >= threshold_ ? "heavy" : "light";
        } catch (const liftlog::Denied &) {
            return "hidden";
        } catch (const liftlog::NotFound &) {
            level = "light";
        }
        Track &t = tracks_[level];
        const std::string account = "receivable:" + a.handle;
        try {
            if (!books_.@@lg_account_exists(«account»)) books_.@@lg_open_account(«account, "asset", currency_»);
        } catch (const ledger::Error &e) {
            return kind(e);
        }
        read_held(t);
        if (!t.failure.empty()) return "unbooked " + t.failure;
        std::vector<Slot> mine;
        for (const auto &b : t.held)
            if (b.who == a.handle) mine.push_back({b.id, b.start});
        const std::size_t before = mine.size();
        if (auto why = book(t, a.handle, mine)) {
            release(mine);
            return "unbooked " + *why;
        }
        const std::int64_t amount = t.sessions * t.fee;
        std::string why = "retryable";
        const auto seq = bill(account, key, amount, why);
        if (!seq) {
            release(mine);
            return "unbilled " + why;
        }
        billed_++;
        booked_ += static_cast<std::int64_t>(mine.size() - before);
        total_ += amount;
        std::string out = level + " billed " + std::to_string(*seq) + " sessions";
        for (const auto &b : mine) out += " " + std::to_string(b.id);
        return out;
    }

    std::string summary() const {
        return "camp " + name_ + " billed " + std::to_string(billed_) + " sessions " + std::to_string(booked_) +
               " total " + std::to_string(total_);
    }

  private:
    // What to print when the key settles the athlete, or nothing when it is new.
    std::optional<std::string> billed(const std::string &key) {
        try {
            return "billed " + std::to_string(books_.@@lg_entry_by_key(«key»));
        } catch (const ledger::NotFound &) {
            return std::nullopt;
        } catch (const ledger::Error &e) {
            return kind(e);
        }
    }

    // Reads every camp booking on the track's resource, once per run.
    void read_held(Track &t) {
        if (t.read) return;
        t.read = true;
        std::int64_t since = first_ * 1000;
        const std::int64_t till = (first_ + days_) * 1000;
        try {
            for (;;) {
                const auto page = cal_.@@cr_bookings(«t.resource, since, till, kBookings»);
                t.held.insert(t.held.end(), page.begin(), page.end());
                if (static_cast<std::int64_t>(page.size()) < kBookings) break;
                since = page.back().start + 1;
            }
        } catch (const cronicle::Error &e) {
            t.held.clear();
            t.failure = kind(e);
        }
    }

    // Books the next session at or after since: its slot, or the kind of
    // the failure in why.
    std::optional<Slot> book_one(const Track &t, const std::string &handle, std::int64_t since, std::string &why) {
        std::int64_t start = 0;
        try {
            start = cal_.@@cr_first_fit(«t.resource, since, length_»);
        } catch (const cronicle::NotFound &) {
            why = "full";
            return std::nullopt;
        } catch (const cronicle::Error &e) {
            why = kind(e);
            return std::nullopt;
        }
        if (start / 1000 >= first_ + days_) {
            why = "full";
            return std::nullopt;
        }
        const std::int64_t stop = start + length_;
        for (int refused = 0;;) {
            try {
                return Slot{cal_.@@cr_book(«t.resource, start, stop, handle»), start};
            } catch (const cronicle::Refused &e) {
                if (++refused == kTries) {
                    why = kind(e);
                    return std::nullopt;
                }
            } catch (const cronicle::Error &e) {
                why = kind(e);
                return std::nullopt;
            }
        }
    }

    // Books sessions until the athlete holds the track's count; the kind of
    // the failure that stopped it.
    std::optional<std::string> book(const Track &t, const std::string &handle, std::vector<Slot> &mine) {
        std::int64_t since = mine.empty() ? first_ * 1000 : (mine.back().start / 1000 + 1) * 1000;
        while (static_cast<std::int64_t>(mine.size()) < t.sessions) {
            std::string why;
            const auto got = book_one(t, handle, since, why);
            if (!got) return why;
            mine.push_back(*got);
            since = (got->start / 1000 + 1) * 1000;
        }
        return std::nullopt;
    }

    void release(const std::vector<Slot> &mine) {
        for (const auto &b : mine) cal_.@@cr_cancel(«b.id»);
    }

    // Posts the draft: the entry's sequence number, or nothing if no post committed.
    std::optional<std::int64_t> post(std::int64_t draft, const std::string &key) {
        for (int n = 0; n < kTries; n++) {
            try {
                return books_.@@lg_post(«draft, key, date_»);
            } catch (const ledger::Retryable &) {
                continue;
            }
        }
        // A retryable failure may hide a commit, and only the key can tell.
        try {
            return books_.@@lg_entry_by_key(«key»);
        } catch (const ledger::NotFound &) {
            return std::nullopt;
        }
    }

    // The entry's sequence number, or nothing with the kind of the failure in why.
    std::optional<std::int64_t> bill(const std::string &account, const std::string &key, std::int64_t amount,
                                     std::string &why) {
        const std::int64_t draft = books_.@@lg_new_draft(«"camp"»);
        std::optional<std::int64_t> seq;
        try {
            books_.@@lg_draft_add(«draft, account, amount»);
            books_.@@lg_draft_add(«draft, kIncome, -amount»);
            seq = post(draft, key);
        } catch (const ledger::Error &e) {
            why = kind(e);
        }
        if (!seq) books_.@@lg_draft_discard(«draft»);
        return seq;
    }

    Config cfg_;
    liftlog::Client site_ = liftlog::connect();
    cronicle::Client cal_ = cronicle::connect();
    ledger::Client books_ = ledger::connect();
    std::optional<Session> s_;
    std::string name_, currency_;
    std::int64_t date_ = 0, days_ = 0, length_ = 0, threshold_ = 0, exercise_ = 0, first_ = 0;
    std::map<std::string, Track> tracks_;
    std::vector<liftlog::Athlete> attendees_;
    std::int64_t billed_ = 0, booked_ = 0, total_ = 0;
};

static void run() {
    Config cfg;
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (!f.empty()) cfg[f[0]] = std::vector<std::string>(f.begin() + 1, f.end());
    }
    Camp camp(std::move(cfg));
    if (auto failed = camp.setup()) {
        std::cout << *failed << "\n";
        return;
    }
    std::ostringstream out;
    for (const auto &a : camp.attendees()) out << a.handle << ": " << camp.athlete(a) << "\n";
    out << camp.summary() << "\n";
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
