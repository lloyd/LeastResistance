#include <algorithm>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "liftlog.hpp"

// Makes calls with a token, riding out the rate limit and expired tokens.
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

    // Reads every page; fetch(token, cursor) returns one.
    template <class F>
    auto pages(F fetch) {
        decltype(fetch(token_, std::string()).first) items;
        std::string cursor;
        do {
            auto [page, next] = call([&](const std::string &t) { return fetch(t, cursor); });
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

class Thanker {
  public:
    Thanker(liftlog::Client &client, Session &s) : client_(client), s_(s) {
        me_ = s_.call([&](const std::string &t) { return client_.@@ll_whoami(«t»); });
    }

    std::vector<std::string> thank(std::int64_t first, std::int64_t last) {
        const std::string head = "thank " + std::to_string(first) + " " + std::to_string(last);
        std::vector<liftlog::Workout> workouts;
        try {
            workouts = s_.pages([&](const std::string &t, const std::string &cursor) {
                return client_.@@ll_workouts_list(«t, me_, first, last, cursor, 50»);
            });
        } catch (const liftlog::Invalid &) {
            return {head + ": bad range"};
        }
        std::vector<std::vector<liftlog::Comment>> threads;
        std::set<std::int64_t> author_set;
        for (const auto &w : workouts) {
            threads.push_back(comments(w.id));
            for (const auto &k : threads.back())
                if (k.author != me_) author_set.insert(k.author);
        }
        const std::vector<std::int64_t> authors(author_set.begin(), author_set.end());
        std::map<std::int64_t, std::string> handles;
        for (std::size_t i = 0; i < authors.size(); i += 50) {
            const std::vector<std::int64_t> ids(authors.begin() + static_cast<std::ptrdiff_t>(i),
                                                authors.begin() + static_cast<std::ptrdiff_t>(std::min(i + 50, authors.size())));
            for (const auto &a : s_.call([&](const std::string &t) { return client_.@@ll_athletes_get_many(«t, ids»); }))
                handles[a.id] = a.handle;
        }
        std::vector<std::string> out;
        int replied = 0, removed = 0;
        for (std::size_t i = 0; i < workouts.size(); i++) {
            std::vector<std::pair<std::string, std::int64_t>> want;
            for (const auto &k : threads[i])
                if (k.author != me_) want.emplace_back("thanks @" + handles[k.author] + " re #" + std::to_string(k.id), k.id);
            std::set<std::string> kept;
            for (const auto &k : threads[i]) {
                if (k.author != me_ || !k.text.starts_with("thanks @")) continue;
                const bool wanted = std::any_of(want.begin(), want.end(), [&](const auto &x) { return x.first == k.text; });
                if (wanted && kept.insert(k.text).second) continue;
                s_.call([&](const std::string &t) {
                    client_.@@ll_comment_delete(«t, k.id»);
                    return true;
                });
                removed++;
                out.push_back("removed " + std::to_string(k.id));
            }
            for (const auto &[text, target] : want) {
                if (kept.contains(text)) continue;
                const std::int64_t id = reply(workouts[i].id, text);
                replied++;
                out.push_back("reply " + std::to_string(id) + " to " + std::to_string(target));
            }
        }
        out.push_back(head + ": " + std::to_string(replied) + " replied, " + std::to_string(removed) + " removed");
        return out;
    }

  private:
    std::vector<liftlog::Comment> comments(std::int64_t workout) {
        return s_.pages([&](const std::string &t, const std::string &cursor) {
            return client_.@@ll_comments_list(«t, "workout", workout, cursor, 50»);
        });
    }

    // Posts a reply exactly once and returns its id.
    std::int64_t reply(std::int64_t workout, const std::string &text) {
        for (;;) {
            try {
                return s_.call([&](const std::string &t) { return client_.@@ll_comment_post(«t, "workout", workout, text»); });
            } catch (const liftlog::Retryable &) {
                // A lost answer still left the reply behind.
                for (const auto &k : comments(workout))
                    if (k.author == me_ && k.text == text) return k.id;
            }
        }
    }

    liftlog::Client &client_;
    Session &s_;
    std::int64_t me_ = 0;
};

static void run() {
    std::string line, word, handle, password;
    std::getline(std::cin, line);
    std::istringstream(line) >> word >> handle >> password;
    auto client = liftlog::connect();
    std::optional<Session> s;
    try {
        s.emplace(client, handle, password);
    } catch (const liftlog::Denied &) {
        std::cout << "login denied\n";
        return;
    }
    Thanker th(client, *s);
    std::ostringstream out;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::int64_t first = 0, last = 0;
        if (in >> word >> first >> last && word == "thank")
            for (const auto &x : th.thank(first, last)) out << x << "\n";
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
