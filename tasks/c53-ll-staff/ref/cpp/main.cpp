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

// Runs club commands as whoever logged in last.
class Script {
  public:
    explicit Script(liftlog::Client &client) : client_(client) {}

    std::vector<std::string> login(const std::string &handle, const std::string &password) {
        try {
            token_ = client_.@@ll_login(«handle, password»);
        } catch (const liftlog::Denied &) {
            token_.reset();
            return {handle + ": login denied"};
        }
        me_ = client_.@@ll_whoami(«*token_»);
        return {};
    }

    std::vector<std::string> run(const std::string &cmd, const std::string &name, const std::vector<std::string> &args) {
        if (!token_) return {name + ": no session"};
        const std::string &token = *token_;
        liftlog::Club club;
        try {
            club = client_.@@ll_club_find(«token, name»);
        } catch (const liftlog::NotFound &) {
            return {name + ": no such club"};
        } catch (const liftlog::Invalid &) {
            return {name + ": no such club"};
        }
        std::vector<std::string> lines;
        if (cmd == "invite")
            lines = invite(token, club, args);
        else if (cmd == "staff")
            lines = staff(token, club, args);
        else
            lines.push_back(single(token, cmd, club, args));
        for (auto &x : lines) x = name + ": " + x;
        return lines;
    }

  private:
    // The athlete's id, or 0 if no athlete has the handle.
    std::int64_t athlete(const std::string &token, const std::string &handle) {
        auto it = ids_.find(handle);
        if (it != ids_.end()) return it->second;
        std::int64_t id = 0;
        try {
            id = client_.@@ll_athlete_find(«token, handle»).id;
        } catch (const liftlog::NotFound &) {
            id = 0;
        } catch (const liftlog::Invalid &) {
            id = 0;
        }
        ids_[handle] = id;
        return id;
    }

    std::string single(const std::string &token, const std::string &cmd, const liftlog::Club &club,
                       const std::vector<std::string> &args) {
        if (cmd == "join") {
            try {
                client_.@@ll_club_join(«token, club.id»);
                return "joined";
            } catch (const liftlog::Denied &) {
                return "not invited";
            } catch (const liftlog::Conflict &) {
                return "already a member";
            }
        }
        if (cmd == "leave") {
            try {
                client_.@@ll_club_leave(«token, club.id»);
                return "left";
            } catch (const liftlog::NotFound &) {
                return "not a member";
            } catch (const liftlog::Conflict &) {
                return "owner cannot leave";
            }
        }
        const std::string &who = args.at(0);
        const std::int64_t a = athlete(token, who);
        if (a == 0) return who + " unknown";
        if (cmd == "kick") {
            try {
                client_.@@ll_club_kick(«token, club.id, a»);
                return "removed " + who;
            } catch (const liftlog::NotFound &) {
                return who + " not a member";
            } catch (const liftlog::Denied &) {
                return "may not remove " + who;
            } catch (const liftlog::Conflict &) {
                return who + " is the owner";
            }
        }
        try {
            client_.@@ll_club_transfer(«token, club.id, a»);
            return "handed to " + who;
        } catch (const liftlog::NotFound &) {
            return who + " not a member";
        } catch (const liftlog::Denied &) {
            return "not the owner";
        } catch (const liftlog::Conflict &) {
            return "already yours";
        }
    }

    std::vector<std::string> invite(const std::string &token, const liftlog::Club &club, const std::vector<std::string> &handles) {
        std::string role;
        try {
            role = client_.@@ll_club_role(«token, club.id, me_»);
        } catch (const liftlog::NotFound &) {
            role.clear();
        }
        if (role != "owner" && role != "admin") return {"not an admin"};
        std::vector<std::string> out;
        for (const auto &who : handles) {
            const std::int64_t a = athlete(token, who);
            if (a == 0) {
                out.push_back(who + " unknown");
                continue;
            }
            try {
                client_.@@ll_club_invite(«token, club.id, a»);
                out.push_back("invited " + who);
            } catch (const liftlog::Conflict &) {
                out.push_back(who + " already in");
            }
        }
        return out;
    }

    std::vector<std::string> staff(const std::string &token, const liftlog::Club &club, const std::vector<std::string> &handles) {
        if (club.owner != me_) return {"not the owner"};
        std::map<std::int64_t, std::string> roles;
        std::string cursor;
        do {
            auto [page, next] = client_.@@ll_club_members(«token, club.id, cursor, 50»);
            for (const auto &m : page) roles[m.athlete] = m.role;
            cursor = next;
        } while (!cursor.empty());
        std::vector<std::string> out;
        std::set<std::int64_t> wanted;
        for (const auto &who : handles) {
            const std::int64_t a = athlete(token, who);
            if (a == 0) {
                out.push_back(who + " unknown");
            } else if (a == me_) {
                out.push_back(who + " is the owner");
            } else if (!roles.contains(a)) {
                out.push_back(who + " not a member");
            } else {
                wanted.insert(a);
                if (roles[a] == "member") {
                    client_.@@ll_club_set_role(«token, club.id, a, "admin"»);
                    roles[a] = "admin";
                    out.push_back("promoted " + who);
                }
            }
        }
        std::vector<std::int64_t> drop;
        for (const auto &[a, r] : roles)
            if (r == "admin" && !wanted.contains(a)) drop.push_back(a);
        std::vector<std::pair<std::string, std::int64_t>> handle_of;
        for (std::size_t i = 0; i < drop.size(); i += 50) {
            const std::vector<std::int64_t> ids(drop.begin() + static_cast<std::ptrdiff_t>(i),
                                                drop.begin() + static_cast<std::ptrdiff_t>(std::min(i + 50, drop.size())));
            for (const auto &x : client_.@@ll_athletes_get_many(«token, ids»)) handle_of.emplace_back(x.handle, x.id);
        }
        std::sort(handle_of.begin(), handle_of.end());
        for (const auto &[handle, a] : handle_of) {
            client_.@@ll_club_set_role(«token, club.id, a, "member"»);
            roles[a] = "member";
            out.push_back("demoted " + handle);
        }
        out.push_back(std::to_string(std::count_if(roles.begin(), roles.end(), [](const auto &kv) { return kv.second == "admin"; })) +
                      " admins");
        return out;
    }

    liftlog::Client &client_;
    std::optional<std::string> token_;
    std::int64_t me_ = 0;
    std::map<std::string, std::int64_t> ids_;
};

static void run() {
    auto client = liftlog::connect();
    Script s(client);
    std::ostringstream out;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::vector<std::string> f;
        for (std::string w; in >> w;) f.push_back(w);
        if (f.size() < 2) continue;
        const std::vector<std::string> args(f.begin() + 2, f.end());
        for (const auto &x : f[0] == "login" ? s.login(f[1], args.empty() ? "" : args[0]) : s.run(f[0], f[1], args)) out << x << "\n";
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
