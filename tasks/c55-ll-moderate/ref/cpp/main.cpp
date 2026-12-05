#include <algorithm>
#include <cctype>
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

static bool offensive(const std::string &text, const std::set<std::string> &banned) {
    std::string word;
    for (std::size_t i = 0; i <= text.size(); i++) {
        const unsigned char ch = i < text.size() ? static_cast<unsigned char>(text[i]) : ' ';
        if (std::isalpha(ch)) {
            word += static_cast<char>(std::tolower(ch));
            continue;
        }
        if (banned.contains(word)) return true;
        word.clear();
    }
    return false;
}

class Moderator {
  public:
    Moderator(liftlog::Client &client, Session &s) : client_(client), s_(s) {
        me_ = s_.call([&](const std::string &t) { return client_.@@ll_whoami(«t»); });
    }

    std::vector<std::string> moderate(const std::string &name, const std::set<std::string> &banned) {
        std::int64_t club = 0;
        try {
            club = s_.call([&](const std::string &t) { return client_.@@ll_club_find(«t, name»); }).id;
        } catch (const liftlog::NotFound &) {
            return {name + ": no such club"};
        } catch (const liftlog::Invalid &) {
            return {name + ": no such club"};
        }
        std::string role;
        try {
            role = s_.call([&](const std::string &t) { return client_.@@ll_club_role(«t, club, me_»); });
        } catch (const liftlog::NotFound &) {
            role.clear();
        }
        if (role != "owner" && role != "admin") return {name + ": not a moderator"};
        std::vector<liftlog::Comment> comments;
        std::string cursor;
        do {
            auto [page, next] = s_.call([&](const std::string &t) { return client_.@@ll_comments_list(«t, "club", club, cursor, 50»); });
            comments.insert(comments.end(), page.begin(), page.end());
            cursor = next;
        } while (!cursor.empty());
        std::vector<liftlog::Comment> bad;
        std::set<std::int64_t> author_set;
        for (const auto &k : comments) {
            if (!offensive(k.text, banned)) continue;
            bad.push_back(k);
            author_set.insert(k.author);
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
        std::map<std::string, std::pair<std::int64_t, int>> strikes;
        for (const auto &k : bad) {
            s_.call([&](const std::string &t) {
                client_.@@ll_comment_delete(«t, k.id»);
                return true;
            });
            out.push_back("removed " + std::to_string(k.id) + " by " + handles[k.author]);
            if (k.author != me_) {
                auto &st = strikes[handles[k.author]];
                st.first = k.author;
                st.second++;
            }
        }
        auto count = static_cast<std::int64_t>(comments.size() - bad.size());
        int warned = 0, kicked = 0;
        for (const auto &[h, st] : strikes) {
            if (st.second == 1) {
                post(club, "@" + h + " please keep it civil", count);
                count++;
                warned++;
                out.push_back("warned " + h);
                continue;
            }
            const std::int64_t a = st.first;
            try {
                s_.call([&](const std::string &t) {
                    client_.@@ll_club_kick(«t, club, a»);
                    return true;
                });
                kicked++;
                out.push_back("kicked " + h);
            } catch (const liftlog::Denied &) {
                out.push_back(h + ": may not kick");
            } catch (const liftlog::NotFound &) {
                out.push_back(h + ": already gone");
            }
        }
        if (!bad.empty()) post(club, "Moderated: " + std::to_string(bad.size()) + " removed", count);
        out.push_back(name + ": " + std::to_string(bad.size()) + " removed, " + std::to_string(warned) + " warned, " +
                      std::to_string(kicked) + " kicked");
        return out;
    }

  private:
    // Posts a club comment exactly once; count is how many the club had before.
    void post(std::int64_t club, const std::string &text, std::int64_t count) {
        for (;;) {
            try {
                s_.call([&](const std::string &t) { return client_.@@ll_comment_post(«t, "club", club, text»); });
                return;
            } catch (const liftlog::Retryable &) {
                // A lost answer still left the comment behind.
                if (s_.call([&](const std::string &t) { return client_.@@ll_comments_count(«t, "club", club»); }) > count) return;
            }
        }
    }

    liftlog::Client &client_;
    Session &s_;
    std::int64_t me_ = 0;
};

static void run() {
    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);)
        if (line.find_first_not_of(" \t\r") != std::string::npos) lines.push_back(line);
    std::istringstream head(lines.at(0));
    std::string word, handle, password;
    head >> word >> handle >> password;
    auto client = liftlog::connect();
    std::optional<Session> s;
    try {
        s.emplace(client, handle, password);
    } catch (const liftlog::Denied &) {
        std::cout << "login denied\n";
        return;
    }
    Moderator mod(client, *s);
    std::ostringstream out;
    for (std::size_t i = 1; i < lines.size(); i++) {
        std::istringstream in(lines[i]);
        std::string cmd, name;
        in >> cmd >> name;
        if (cmd != "moderate") continue;
        std::set<std::string> banned;
        for (std::string w; in >> w;) banned.insert(w);
        for (const auto &x : mod.moderate(name, banned)) out << x << "\n";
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
