#include <algorithm>
#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "docweave.hpp"
#include "liftlog.hpp"
#include "parcelpost.hpp"

constexpr std::int64_t kPage = 50;
constexpr std::size_t kBatch = 50;
constexpr int kTries = 3;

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

static std::string kind(const docweave::Error &e) {
    if (dynamic_cast<const docweave::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const docweave::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const docweave::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const docweave::Nesting *>(&e)) return "nesting";
    if (dynamic_cast<const docweave::Broken *>(&e)) return "broken";
    return "busy";
}

static std::string kind(const parcelpost::Error &e) {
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

// Gives up a medal, with the reason.
struct Unshipped {
    std::string why;
};

// A ranked contender with the record they are ranked by.
struct Entry {
    liftlog::Athlete athlete;
    liftlog::Record record;
};

using Config = std::map<std::string, std::vector<std::string>>;
using Notes = std::map<std::string, std::string>;

class Awards {
  public:
    Awards(Config cfg, std::map<std::string, std::string> addresses)
        : cfg_(std::move(cfg)), addresses_(std::move(addresses)) {
        lift_ = cfg_["lift"][0];
        since_ = std::stoll(cfg_["since"][0]);
        prefix_ = cfg_["prefix"][0];
        const auto &p = cfg_["post"];
        account_ = p[0];
        origin_ = p[1];
        carrier_ = p[2];
        service_ = p[3];
        for (const auto &x : cfg_["medal"]) medal_.push_back(std::stoll(x));
        budget_ = std::stoll(cfg_["budget"][0]);
        places_ = std::stoll(cfg_["winners"][0]);
    }

    std::vector<std::string> run() {
        if (auto failed = setup()) return {*failed};
        int hidden = 0;
        const std::vector<Entry> ranked = ranking(hidden);
        std::vector<std::string> out{"ranked " + std::to_string(ranked.size()) + " hidden " + std::to_string(hidden)};
        const std::size_t n = std::min(ranked.size(), static_cast<std::size_t>(places_));
        for (std::size_t i = 0; i < n; i++) out.push_back(winner(static_cast<std::int64_t>(i) + 1, ranked[i]));
        std::string balance;
        try {
            balance = std::to_string(post_.@@pp_balance(«account_»));
        } catch (const parcelpost::Error &e) {
            balance = kind(e);
        }
        out.push_back("awarded " + std::to_string(n) + " shipped " + std::to_string(shipped_) + " postage " +
                      std::to_string(postage_) + " noted " + std::to_string(noted_) + " balance " + balance);
        return out;
    }

  private:
    liftlog::Client site_ = liftlog::connect();
    docweave::Client docs_ = docweave::connect();
    parcelpost::Client post_ = parcelpost::connect();
    std::optional<Session> s_;
    Config cfg_;
    std::map<std::string, std::string> addresses_;
    std::string lift_, prefix_, account_, origin_, carrier_, service_;
    std::int64_t since_ = 0, budget_ = 0, places_ = 0, me_ = 0, exercise_ = 0;
    std::vector<std::int64_t> medal_;
    std::vector<liftlog::Athlete> contenders_;
    std::int64_t shipped_ = 0, postage_ = 0, noted_ = 0;

    // Logs in and finds the club, the lift and the contenders; the line to
    // print when one of them fails.
    std::optional<std::string> setup() {
        try {
            s_.emplace(site_, cfg_["coach"][0], cfg_["coach"][1]);
        } catch (const liftlog::Error &e) {
            return "coach: " + kind(e);
        }
        Session &s = *s_;
        me_ = s.call([&](const std::string &t) { return site_.@@ll_whoami(«t»); });
        liftlog::Club club;
        try {
            club = s.call([&](const std::string &t) { return site_.@@ll_club_find(«t, cfg_["club"][0]»); });
        } catch (const liftlog::Error &e) {
            return "club: " + kind(e);
        }
        try {
            exercise_ = s.call([&](const std::string &t) { return site_.@@ll_exercise_find(«t, lift_»); }).id;
        } catch (const liftlog::Error &e) {
            return "lift: " + kind(e);
        }
        const auto members = s.every<liftlog::Member>(
            [&](const std::string &t, const std::string &cursor) { return site_.@@ll_club_members(«t, club.id, cursor, kPage»); });
        std::vector<std::int64_t> ids;
        for (const auto &m : members)
            if (m.athlete != me_) ids.push_back(m.athlete);
        for (std::size_t i = 0; i < ids.size(); i += kBatch) {
            const std::vector<std::int64_t> chunk(ids.begin() + i, ids.begin() + std::min(ids.size(), i + kBatch));
            auto got = s.call([&](const std::string &t) { return site_.@@ll_athletes_get_many(«t, chunk»); });
            contenders_.insert(contenders_.end(), got.begin(), got.end());
        }
        return std::nullopt;
    }

    // The ranked contenders, best first; counts the hidden ones.
    std::vector<Entry> ranking(int &hidden) {
        std::vector<Entry> ranked;
        for (const auto &a : contenders_) {
            std::vector<liftlog::Record> records;
            try {
                records = s_->every<liftlog::Record>([&](const std::string &t, const std::string &cursor) {
                    return site_.@@ll_records_since(«t, a.id, since_, cursor, kPage»);
                });
            } catch (const liftlog::Denied &) {
                hidden++;
                continue;
            }
            for (const auto &r : records)
                if (r.exercise == exercise_) ranked.push_back({a, r});
        }
        std::stable_sort(ranked.begin(), ranked.end(), [](const Entry &x, const Entry &y) {
            if (x.record.grams != y.record.grams) return x.record.grams > y.record.grams;
            if (x.record.day != y.record.day) return x.record.day < y.record.day;
            return x.athlete.id < y.athlete.id;
        });
        return ranked;
    }

    // Adds the certificate's nodes to a builder.
    static void fill(docweave::Builder &b, const std::string &handle, std::int64_t place, std::int64_t grams) {
        const std::string title = "Place " + std::to_string(place);
        const std::string text = handle + " lifted " + std::to_string(grams) + " g";
        b.@@dw_attr(«"who", handle»);
        b.@@dw_attr(«"place", std::to_string(place)»);
        b.@@dw_attr(«"grams", std::to_string(grams)»);
        b.@@dw_open_section(«title»);
        b.@@dw_para(«text»);
        b.@@dw_close_section();
    }

    // Builds and commits the certificate; throws the failure that ends it.
    void certificate(const std::string &doc, const std::string &handle, std::int64_t place, std::int64_t grams) {
        for (int build = 1;; build++) {
            docweave::Builder b = docs_.@@dw_begin(«doc»);
            try {
                fill(b, handle, place, grams);
            } catch (const docweave::Broken &) {
                b.@@dw_abandon();
                if (build == kTries) throw;
                continue;
            } catch (const docweave::Error &) {
                b.@@dw_abandon();
                throw;
            }
            for (int attempt = 1;; attempt++) {
                try {
                    b.@@dw_commit();
                    return;
                } catch (const docweave::Busy &) {
                    if (attempt == kTries) {
                        b.@@dw_abandon();
                        throw;
                    }
                }
            }
        }
    }

    // Quotes and buys the parcel's label; returns it with its price.
    std::pair<std::string, std::int64_t> buy(const std::string &parcel) {
        std::string quote = post_.@@pp_get_quote(«parcel, carrier_, service_»);
        const std::int64_t price = post_.@@pp_quote_price(«quote»);
        if (price > budget_) throw Unshipped{"dear"};
        for (int failed = 0;;) {
            try {
                return {post_.@@pp_buy_label(«quote»), price};
            } catch (const parcelpost::Retryable &) {
                if (++failed == kTries) throw;
            } catch (const parcelpost::Expired &) {
                quote = post_.@@pp_get_quote(«parcel, carrier_, service_»);
            }
        }
    }

    std::string tracking(const std::string &label) { return post_.@@pp_label_tracking(«label»); }

    void journal(const std::string &doc, std::int64_t root, const std::string &key, const std::string &value) {
        docs_.@@dw_set_attr(«doc, root, key, value»);
    }

    // The parcel's status; a parcel that is gone counts as cancelled.
    std::string status_of(const std::string &parcel) {
        try {
            return post_.@@pp_parcel_status(«parcel»);
        } catch (const parcelpost::NotFound &) {
            return "cancelled";
        }
    }

    // The medal's part of the winner's line.
    std::string ship(const std::string &doc, std::int64_t root, const Notes &notes, const std::string &handle) {
        if (notes.count("label")) return "sent " + tracking("L" + notes.at("label"));
        const auto to = addresses_.find(handle);
        if (to == addresses_.end()) return "noaddress";
        std::string parcel;
        if (notes.count("parcel")) {
            parcel = "P" + notes.at("parcel");
            const std::string status = status_of(parcel);
            if (status == "cancelled") {
                parcel.clear();
            } else if (status != "created") {
                // The label was bought, but the run stopped before journaling it.
                const std::string label = post_.@@pp_parcel_label(«parcel»);
                journal(doc, root, "label", label.substr(1));
                shipped_++;
                return "shipped " + tracking(label);
            }
        }
        if (parcel.empty()) {
            try {
                parcel = post_.@@pp_create_parcel(«account_, medal_[0], medal_[1], medal_[2], medal_[3]»);
            } catch (const parcelpost::Error &e) {
                return "unshipped " + kind(e);
            }
            journal(doc, root, "parcel", parcel.substr(1));
        }
        std::pair<std::string, std::int64_t> bought;
        std::string why;
        try {
            post_.@@pp_set_route(«parcel, origin_, to->second»);
            bought = buy(parcel);
        } catch (const parcelpost::Error &e) {
            why = kind(e);
        } catch (const Unshipped &e) {
            why = e.why;
        }
        if (!why.empty()) {
            post_.@@pp_cancel_parcel(«parcel»);
            docs_.@@dw_del_attr(«doc, root, "parcel"»);
            return "unshipped " + why;
        }
        journal(doc, root, "label", bought.first.substr(1));
        shipped_++;
        postage_ += bought.second;
        return "shipped " + tracking(bought.first);
    }

    // The id of a comment of yours with the text on the record.
    std::optional<std::int64_t> posted(std::int64_t record, const std::string &text) {
        const auto comments = s_->every<liftlog::Comment>([&](const std::string &t, const std::string &cursor) {
            return site_.@@ll_comments_list(«t, "record", record, cursor, kPage»);
        });
        for (const auto &c : comments)
            if (c.author == me_ && c.text == text) return c.id;
        return std::nullopt;
    }

    // Posts the comment unless it is there already; returns its id.
    std::int64_t note_once(std::int64_t record, const std::string &text) {
        if (auto id = posted(record, text)) return *id;
        for (int posts = 1;; posts++) {
            try {
                return s_->call([&](const std::string &t) { return site_.@@ll_comment_post(«t, "record", record, text»); });
            } catch (const liftlog::Retryable &) {
                // A lost answer may hide a comment that was posted after all.
                if (auto id = posted(record, text)) return *id;
                if (posts == kTries) throw;
            }
        }
    }

    // The comment's part of the winner's line.
    std::string comment(const std::string &doc, std::int64_t root, const Notes &notes, std::int64_t record,
                        const std::string &text) {
        if (notes.count("comment")) return "comment " + notes.at("comment");
        std::int64_t id = 0;
        try {
            id = note_once(record, text);
        } catch (const liftlog::Error &e) {
            return "uncommented " + kind(e);
        }
        journal(doc, root, "comment", std::to_string(id));
        noted_++;
        return "comment " + std::to_string(id);
    }

    std::string winner(std::int64_t place, const Entry &e) {
        const std::string &handle = e.athlete.handle;
        const std::int64_t grams = e.record.grams;
        const std::string doc = prefix_ + std::to_string(e.athlete.id);
        const std::string head =
            handle + ": place " + std::to_string(place) + " " + std::to_string(grams) + " g doc " + doc;
        std::string made = "kept";
        try {
            if (!docs_.@@dw_exists(«doc»)) {
                certificate(doc, handle, place, grams);
                made = "made";
            }
        } catch (const docweave::Error &err) {
            return head + " " + kind(err);
        }
        const std::int64_t root = docs_.@@dw_root(«doc»);
        Notes notes;
        for (const auto &[key, value] : docs_.@@dw_attrs(«doc, root»)) notes[key] = value;
        if (!notes.count("who") || notes["who"] != handle) return head + " taken";
        const std::string sent = ship(doc, root, notes, handle);
        const std::string text = "Place " + std::to_string(place) + " in " + lift_ + ": " + std::to_string(grams) + " g";
        return head + " " + made + " " + sent + " " + comment(doc, root, notes, e.record.id, text);
    }
};

int main() {
    try {
        Config cfg;
        std::map<std::string, std::string> addresses;
        std::string line;
        while (std::getline(std::cin, line)) {
            std::istringstream in(line);
            std::vector<std::string> f;
            std::string w;
            while (in >> w) f.push_back(w);
            if (f.empty()) continue;
            if (f[0] == "address") {
                addresses.emplace(f[1], f[2]);
            } else {
                cfg[f[0]] = {f.begin() + 1, f.end()};
            }
        }
        Awards awards(std::move(cfg), std::move(addresses));
        for (const auto &x : awards.run()) std::cout << x << "\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    } catch (...) {
        std::cerr << "unexpected failure\n";
        return 1;
    }
    return 0;
}
