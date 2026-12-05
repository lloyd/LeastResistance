#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "liftlog.hpp"

// Makes calls with a token, riding out the rate limit, expired tokens and
// retryable trouble, which on this site never takes effect.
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
            } catch (const liftlog::Retryable &) {
                continue;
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

struct Workout {
    std::string key, title;
    std::int64_t day = 0;
    std::vector<std::tuple<std::string, std::int64_t, std::int64_t>> sets;
};

static std::vector<Workout> parse(const std::vector<std::string> &lines) {
    std::vector<Workout> out;
    for (std::size_t i = 1; i < lines.size(); i++) {
        std::istringstream in(lines[i]);
        std::string cmd;
        in >> cmd;
        if (cmd == "workout") {
            Workout w;
            in >> w.key >> w.day >> w.title;
            out.push_back(w);
        } else if (cmd == "set" && !out.empty()) {
            std::string name;
            std::int64_t grams = 0, reps = 0;
            in >> name >> grams >> reps;
            out.back().sets.emplace_back(name, grams, reps);
        }
    }
    return out;
}

class Importer {
  public:
    Importer(liftlog::Client &client, Session &s, std::int64_t me) : client_(client), s_(s), me_(me) {}

    // Imports one workout; returns the line to print and whether it was imported.
    std::pair<std::string, bool> run(const Workout &w) {
        const std::string &key = w.key;
        std::optional<liftlog::Workout> found;
        try {
            found = s_.call([&](const std::string &t) { return client_.@@ll_workout_find(«t, me_, key»); });
        } catch (const liftlog::Invalid &) {
            return {key + ": invalid", false};
        } catch (const liftlog::NotFound &) {
            found = std::nullopt;
        }
        if (found) return {key + ": exists as " + std::to_string(found->id), false};
        if (w.sets.empty()) return {key + ": empty", false};
        std::vector<std::int64_t> ids;
        for (const auto &[name, grams, reps] : w.sets) {
            auto id = exercise_id(name);
            if (!id) return {key + ": unknown exercise " + name, false};
            ids.push_back(*id);
        }
        std::int64_t upload = 0;
        try {
            upload = s_.call([&](const std::string &t) { return client_.@@ll_upload_begin(«t, w.day, w.title, key»); });
        } catch (const liftlog::Invalid &) {
            return {key + ": invalid", false};
        }
        try {
            for (std::size_t i = 0; i < ids.size(); i++) {
                const auto &[name, grams, reps] = w.sets[i];
                const std::int64_t ex = ids[i], g = grams, r = reps;
                s_.call([&](const std::string &t) { return client_.@@ll_upload_add(«t, upload, ex, g, r»); });
            }
        } catch (const liftlog::Invalid &) {
            s_.call([&](const std::string &t) {
                client_.@@ll_upload_abort(«t, upload»);
                return true;
            });
            return {key + ": invalid", false};
        }
        const std::int64_t id = s_.call([&](const std::string &t) { return client_.@@ll_upload_commit(«t, upload»); });
        return {key + ": imported as " + std::to_string(id), true};
    }

  private:
    std::optional<std::int64_t> exercise_id(const std::string &name) {
        auto it = exercises_.find(name);
        if (it != exercises_.end()) return it->second;
        std::optional<std::int64_t> id;
        try {
            id = s_.call([&](const std::string &t) { return client_.@@ll_exercise_find(«t, name»); }).id;
        } catch (const liftlog::NotFound &) {
            id = std::nullopt;
        } catch (const liftlog::Invalid &) {
            id = std::nullopt;
        }
        exercises_[name] = id;
        return id;
    }

    liftlog::Client &client_;
    Session &s_;
    std::int64_t me_;
    std::map<std::string, std::optional<std::int64_t>> exercises_;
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
    const std::int64_t me = s->call([&](const std::string &t) { return client.@@ll_whoami(«t»); });
    Importer im(client, *s, me);
    std::ostringstream out;
    int imported = 0;
    for (const auto &w : parse(lines)) {
        auto [line, done] = im.run(w);
        out << line << "\n";
        if (done) imported++;
    }
    out << "imported " << imported << "\n";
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
