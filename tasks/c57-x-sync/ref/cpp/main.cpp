#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ledger.hpp"
#include "liftlog.hpp"

constexpr int kTries = 3;
constexpr std::size_t kBatch = 20;
constexpr std::int64_t kPage = 50;
const std::string kTag = "booked";
const std::string kPool = "pool";

static std::string kind(const ledger::Error &e) {
    if (dynamic_cast<const ledger::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const ledger::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const ledger::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const ledger::Unbalanced *>(&e)) return "unbalanced";
    if (dynamic_cast<const ledger::Closed *>(&e)) return "closed";
    return "retryable";
}

// Makes liftlog calls with a token, riding out the rate limit and expired tokens.
class Session {
  public:
    Session(liftlog::Client &client, std::string handle, std::string password)
        : client_(client), handle_(std::move(handle)), password_(std::move(password)),
          token_(client.@@ll_login(«handle_, password_»)) {}

    const std::string &handle() const { return handle_; }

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

    // Every workout of a paged list; read gets one page from a token and a cursor.
    template <class F>
    std::vector<liftlog::Workout> every(F read) {
        std::vector<liftlog::Workout> items;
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

// The entry's sequence number and the posts made, or nothing if no post committed.
static std::optional<std::pair<std::int64_t, int>> post(ledger::Client &books, std::int64_t draft,
                                                        const std::string &key, std::int64_t date) {
    for (int n = 1; n <= kTries; n++) {
        try {
            return std::make_pair(books.@@lg_post(«draft, key, date»), n);
        } catch (const ledger::Retryable &) {
            continue;
        }
    }
    // A retryable failure may hide a commit, and only the key can tell.
    try {
        return std::make_pair(books.@@lg_entry_by_key(«key»), kTries);
    } catch (const ledger::NotFound &) {
        return std::nullopt;
    }
}

class Sync {
  public:
    Sync(std::int64_t date, std::ostringstream &out) : date_(date), out_(out) {}

    void athlete(const std::string &handle, const std::string &password, std::int64_t first, std::int64_t last) {
        std::optional<Session> opened;
        try {
            opened.emplace(site_, handle, password);
        } catch (const liftlog::Denied &) {
            out_ << handle << ": login denied\n";
            return;
        }
        Session &s = *opened;
        const std::string account = "load:" + handle;
        try {
            if (!books_.@@lg_account_exists(«account»)) {
                books_.@@lg_open_account(«account, "expense", "KGR"»);
                out_ << handle << ": opened " << account << "\n";
            }
        } catch (const ledger::Error &e) {
            out_ << handle << ": " << kind(e) << "\n";
            return;
        }
        const auto me = s.call([&](const std::string &t) { return site_.@@ll_whoami(«t»); });
        std::vector<liftlog::Workout> workouts;
        try {
            for (auto &w : s.every([&](const std::string &t, const std::string &cursor) {
                     return site_.@@ll_workouts_list(«t, me, first, last, cursor, kPage»);
                 })) {
                if (!w.key.empty()) workouts.push_back(w);
            }
        } catch (const liftlog::Invalid &) {
            out_ << handle << ": invalid\n";
            return;
        }
        if (workouts.empty()) return;
        std::set<std::int64_t> booked;
        for (const auto &w : s.every([&](const std::string &t, const std::string &cursor) {
                 return site_.@@ll_workouts_tagged(«t, me, kTag, cursor, kPage»);
             })) {
            booked.insert(w.id);
        }
        std::map<std::int64_t, std::string> result;
        std::vector<liftlog::Workout> todo;
        for (const auto &w : workouts) {
            if (booked.count(w.id)) {
                result[w.id] = "booked";
                continue;
            }
            std::int64_t seq = 0;
            try {
                seq = books_.@@lg_entry_by_key(«"train:" + handle + ":" + w.key»);
            } catch (const ledger::Invalid &) {
                result[w.id] = "invalid";
                continue;
            } catch (const ledger::NotFound &) {
                todo.push_back(w);
                continue;
            }
            tag(s, w.id);
            result[w.id] = "found " + std::to_string(seq);
            found_++;
        }
        std::map<std::int64_t, std::int64_t> volume;
        std::vector<std::int64_t> ids;
        for (const auto &w : todo) {
            volume[w.id] = 0;
            if (w.sets > 0) ids.push_back(w.id);
        }
        for (std::size_t i = 0; i < ids.size(); i += kBatch) {
            const std::vector<std::int64_t> chunk(ids.begin() + static_cast<std::ptrdiff_t>(i),
                                                  ids.begin() + static_cast<std::ptrdiff_t>(std::min(i + kBatch, ids.size())));
            for (const auto &st : s.call([&](const std::string &t) { return site_.@@ll_sets_for_workouts(«t, chunk»); })) {
                volume[st.workout] += st.grams * st.reps;
            }
        }
        for (const auto &w : todo) {
            const std::int64_t load = volume[w.id] / 1000;
            result[w.id] = load > 0 ? post_load(s, account, w, load) : "no load";
        }
        for (const auto &w : workouts) out_ << handle << " " << w.key << ": " << result[w.id] << "\n";
    }

    void summary() { out_ << "posted " << posted_ << " found " << found_ << " load " << total_ << "\n"; }

  private:
    void tag(Session &s, std::int64_t workout) {
        s.call([&](const std::string &t) {
            site_.@@ll_workout_tag(«t, workout, kTag»);
            return true;
        });
    }

    std::string post_load(Session &s, const std::string &account, const liftlog::Workout &w, std::int64_t load) {
        const std::string key = "train:" + s.handle() + ":" + w.key;
        const std::int64_t draft = books_.@@lg_new_draft(«"w" + std::to_string(w.id)»);
        std::optional<std::pair<std::int64_t, int>> done;
        try {
            books_.@@lg_draft_add(«draft, account, load»);
            books_.@@lg_draft_add(«draft, kPool, -load»);
            done = post(books_, draft, key, date_);
        } catch (const ledger::Error &e) {
            books_.@@lg_draft_discard(«draft»);
            return kind(e);
        }
        if (!done) {
            books_.@@lg_draft_discard(«draft»);
            return "gave up";
        }
        tag(s, w.id);
        posted_++;
        total_ += load;
        return "posted " + std::to_string(done->first) + " tries " + std::to_string(done->second);
    }

    liftlog::Client site_ = liftlog::connect();
    ledger::Client books_ = ledger::connect();
    std::int64_t date_;
    std::ostringstream &out_;
    std::int64_t posted_ = 0, found_ = 0, total_ = 0;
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
    std::ostringstream out;
    Sync sync(std::stoll(lines[0][1]), out);
    for (std::size_t i = 1; i < lines.size(); i++) {
        const auto &f = lines[i];
        sync.athlete(f[1], f[2], std::stoll(f[3]), std::stoll(f[4]));
    }
    sync.summary();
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
