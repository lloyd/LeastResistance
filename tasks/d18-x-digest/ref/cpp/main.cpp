#include <cstdint>
#include <cstdio>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "docweave.hpp"
#include "kvtape.hpp"
#include "pulse.hpp"

constexpr std::int64_t kPage = 100;
constexpr int kTries = 3;
const std::string kNext = "next";

static std::string kind(const pulse::Error &e) {
    if (dynamic_cast<const pulse::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const pulse::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const pulse::Conflict *>(&e)) return "conflict";
    return "retryable";
}

static std::string kind(const docweave::Error &e) {
    if (dynamic_cast<const docweave::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const docweave::NotFound *>(&e)) return "not_found";
    if (dynamic_cast<const docweave::Conflict *>(&e)) return "conflict";
    if (dynamic_cast<const docweave::Nesting *>(&e)) return "nesting";
    if (dynamic_cast<const docweave::Broken *>(&e)) return "broken";
    return "busy";
}

static std::string kind(const kvtape::Error &e) {
    if (dynamic_cast<const kvtape::Invalid *>(&e)) return "invalid";
    if (dynamic_cast<const kvtape::NotFound *>(&e)) return "not_found";
    return "conflict";
}

struct Watch {
    std::int64_t sub = 0;
    std::int64_t floor = 0;
    std::string label;
    std::int64_t rejected = 0;
};

struct Config {
    std::string tape, prefix, index, source;
    std::int64_t size = 0, first = 0, until = 0;
    std::vector<Watch> watches;
};

static Config parse(std::istream &in) {
    Config cfg;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream f(line);
        std::string word;
        if (!(f >> word)) continue;
        if (word == "tape") {
            f >> cfg.tape;
        } else if (word == "reports") {
            f >> cfg.prefix;
        } else if (word == "index") {
            f >> cfg.index;
        } else if (word == "window") {
            f >> cfg.size >> cfg.first >> cfg.until;
        } else if (word == "notify") {
            f >> cfg.source;
        } else if (word == "follow") {
            Watch w;
            f >> w.sub >> w.floor;
            f.get();
            std::getline(f, w.label);
            cfg.watches.push_back(w);
        }
    }
    return cfg;
}

static std::string window_prefix(std::int64_t end) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "w:%012lld:", static_cast<long long>(end));
    return buf;
}

static std::int64_t sum(const std::vector<pulse::Event> &evs) {
    std::int64_t s = 0;
    for (const auto &e : evs) s += e.value;
    return s;
}

// Builds a document with a fresh builder from start, running body on it, and
// commits; throws the failure that ends the attempt.
static std::int64_t weave(const std::function<docweave::Builder()> &start,
                          const std::function<void(docweave::Builder &)> &body) {
    for (int build = 1;; build++) {
        docweave::Builder b = start();
        try {
            body(b);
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
                return b.@@dw_commit();
            } catch (const docweave::Busy &) {
                if (attempt == kTries) {
                    b.@@dw_abandon();
                    throw;
                }
            }
        }
    }
}

struct Window {
    const Watch *watch;
    std::vector<pulse::Event> events;
};

static std::int64_t count_events(const std::vector<Window> &report) {
    std::int64_t n = 0;
    for (const auto &r : report) n += static_cast<std::int64_t>(r.events.size());
    return n;
}

class Digest {
  public:
    explicit Digest(Config cfg) : cfg_(std::move(cfg)) {}

    std::string run() {
        try {
            try {
                tapes_.@@open(«cfg_.tape»);
            } catch (const kvtape::NotFound &) {
                tapes_.@@create(«cfg_.tape»);
            }
        } catch (const kvtape::Error &e) {
            out_ << "tape: " << kind(e) << "\n";
            return out_.str();
        }
        const std::int64_t start = next_start();
        out_ << "start " << start << "\n";
        clock_ = events_.@@pu_now();
        const std::vector<Watch *> watches = attach();
        const auto [done, total] = windows(watches, start);
        index();
        if (total > 0) notify(total);
        std::int64_t rejected = 0;
        for (const Watch *w : watches) rejected += w->rejected;
        out_ << "reported " << done << " windows " << total << " events rejected " << rejected << "\n";
        return out_.str();
    }

  private:
    Config cfg_;
    pulse::Client events_ = pulse::connect();
    docweave::Client docs_ = docweave::connect();
    kvtape::Client tapes_ = kvtape::connect();
    std::ostringstream out_;
    std::int64_t clock_ = 0;

    std::int64_t next_start() {
        try {
            return tapes_.@@get(«cfg_.tape, kNext»);
        } catch (const kvtape::NotFound &) {
            return cfg_.first;
        }
    }

    std::string redrive(std::int64_t sub) {
        for (int i = 0; i < kTries; i++) {
            try {
                return "redrove " + std::to_string(events_.@@pu_redrive(«sub»));
            } catch (const pulse::Retryable &) {
                continue;
            }
        }
        return "stalled";
    }

    // The handlers point into cfg_.watches, which never grows after parsing.
    std::vector<Watch *> attach() {
        std::vector<Watch *> attached;
        for (Watch &w : cfg_.watches) {
            Watch *self = &w;
            const pulse::Callback handler = [self](const pulse::Event &ev) {
                if (ev.value >= self->floor) return true;
                self->rejected++;
                return false;
            };
            std::int64_t handled = 0;
            try {
                handled = events_.@@pu_attach(«w.sub, handler»);
            } catch (const pulse::Error &e) {
                out_ << w.sub << ": " << kind(e) << "\n";
                continue;
            }
            std::string text = std::to_string(w.sub) + ": attached " + std::to_string(handled);
            if (!events_.@@pu_dead_letters(«w.sub, 0, 1»).empty()) text += " " + redrive(w.sub);
            out_ << text << "\n";
            attached.push_back(self);
        }
        return attached;
    }

    // The pending events up to tick end, reading no further than needed.
    std::vector<pulse::Event> due(std::int64_t sub, std::int64_t end) {
        std::vector<pulse::Event> got;
        std::int64_t after = 0;
        for (;;) {
            const auto page = events_.@@pu_pending(«sub, after, kPage»);
            for (const auto &e : page)
                if (e.tick <= end) got.push_back(e);
            if (static_cast<std::int64_t>(page.size()) < kPage || page.back().tick > end) return got;
            after = page.back().id;
        }
    }

    std::int64_t render(const std::string &name, std::int64_t start, std::int64_t end,
                        const std::vector<Window> &report) {
        return weave([&] { return docs_.@@dw_begin(«name»); },
                     [&](docweave::Builder &b) {
                         b.@@dw_attr(«"from", std::to_string(start)»);
                         b.@@dw_attr(«"to", std::to_string(end)»);
                         for (const auto &r : report) {
                             if (r.events.empty()) continue;
                             b.@@dw_open_section(«r.watch->label»);
                             b.@@dw_attr(«"sub", std::to_string(r.watch->sub)»);
                             b.@@dw_open_list(«false»);
                             for (const auto &e : r.events) {
                                 const std::string text = "#" + std::to_string(e.id) + " at " +
                                                          std::to_string(e.tick) + ": " + std::to_string(e.value);
                                 b.@@dw_item(«text»);
                             }
                             b.@@dw_close_list();
                             const std::string total = "total " + std::to_string(sum(r.events));
                             b.@@dw_para(«total»);
                             b.@@dw_close_section();
                         }
                     });
    }

    void record(std::int64_t end, const std::vector<Window> &report) {
        const std::string prefix = window_prefix(end);
        std::map<std::string, std::int64_t> live;
        for (auto &[key, value] : tapes_.@@scan(«cfg_.tape, prefix, "", kPage»)) live[key] = value;
        std::vector<std::pair<std::string, std::int64_t>> want = {{prefix + "count", count_events(report)}};
        for (const auto &r : report)
            if (!r.events.empty()) want.emplace_back(prefix + "sub:" + std::to_string(r.watch->sub), sum(r.events));
        for (const auto &[key, value] : want) {
            const auto it = live.find(key);
            if (it == live.end() || it->second != value) tapes_.@@put(«cfg_.tape, key, value»);
        }
        tapes_.@@put(«cfg_.tape, kNext, end»);
    }

    std::pair<std::int64_t, std::int64_t> windows(const std::vector<Watch *> &watches, std::int64_t start) {
        std::int64_t done = 0, total = 0;
        while (start + cfg_.size <= cfg_.until) {
            const std::int64_t end = start + cfg_.size;
            if (clock_ < end) {
                events_.@@pu_advance_to(«end»);
                clock_ = end;
            }
            std::vector<std::vector<pulse::Event>> dues;
            std::vector<Window> report;
            for (const Watch *w : watches) {
                dues.push_back(due(w->sub, end));
                Window r{w, {}};
                for (const auto &e : dues.back())
                    if (e.tick > start) r.events.push_back(e);
                report.push_back(std::move(r));
            }
            const std::string name = cfg_.prefix + std::to_string(end);
            std::string how = "kept";
            try {
                if (!docs_.@@dw_exists(«name»)) how = "made " + std::to_string(render(name, start, end, report));
            } catch (const docweave::Error &e) {
                out_ << end << ": " << kind(e) << "\n";
                break;
            }
            record(end, report);
            std::int64_t acked = 0;
            for (std::size_t i = 0; i < watches.size(); i++)
                if (!dues[i].empty()) acked += events_.@@pu_ack(«watches[i]->sub, dues[i].back().id»);
            const std::int64_t count = count_events(report);
            out_ << end << ": " << name << " " << how << " events " << count << " acked " << acked << "\n";
            done++;
            total += count;
            start = end;
        }
        return {done, total};
    }

    // The root of the existing index and the END of the last window it lists.
    std::pair<std::int64_t, std::int64_t> listed_upto(const std::string &name) {
        const std::int64_t root = docs_.@@dw_root(«name»);
        const auto kids = docs_.@@dw_children(«name, root»);
        if (kids.empty()) return {root, 0};
        const std::int64_t last = kids.back();
        try {
            return {root, std::stoll(docs_.@@dw_get_attr(«name, last, "to"»))};
        } catch (const docweave::NotFound &) {
            return {root, 0};
        }
    }

    std::vector<std::pair<std::int64_t, std::int64_t>> recorded_after(std::int64_t upto) {
        std::vector<std::pair<std::int64_t, std::int64_t>> found;
        std::string after;
        for (;;) {
            const auto page = tapes_.@@scan(«cfg_.tape, "w:", after, kPage»);
            for (const auto &[key, value] : page) {
                const std::int64_t end = std::stoll(key.substr(2, 12));
                const bool counts = key.size() >= 6 && key.compare(key.size() - 6, 6, ":count") == 0;
                if (counts && end > upto) found.emplace_back(end, value);
            }
            if (static_cast<std::int64_t>(page.size()) < kPage) return found;
            after = page.back().first;
        }
    }

    void index() {
        const std::string &name = cfg_.index;
        bool exists = false;
        try {
            exists = docs_.@@dw_exists(«name»);
        } catch (const docweave::Error &e) {
            out_ << "index: " << kind(e) << "\n";
            return;
        }
        const auto [root, upto] = exists ? listed_upto(name) : std::pair<std::int64_t, std::int64_t>{0, 0};
        const auto fresh = recorded_after(upto);
        if (fresh.empty()) {
            out_ << "index " << name << " added 0\n";
            return;
        }
        try {
            weave(
                [&, root = root] {
                    return exists ? docs_.@@dw_graft(«name, root, -1») : docs_.@@dw_begin(«name»);
                },
                [&](docweave::Builder &b) {
                    for (const auto &[end, n] : fresh) {
                        const std::string text = std::to_string(end) + ": " + std::to_string(n) + " events";
                        b.@@dw_open_para();
                        b.@@dw_attr(«"to", std::to_string(end)»);
                        b.@@dw_plain(«text»);
                        b.@@dw_close_para();
                    }
                });
        } catch (const docweave::Error &e) {
            out_ << "index: " << kind(e) << "\n";
            return;
        }
        out_ << "index " << name << " added " << fresh.size() << "\n";
    }

    void notify(std::int64_t count) {
        for (int i = 0; i < kTries; i++) {
            try {
                const std::int64_t id = events_.@@pu_publish(«cfg_.source, count»);
                out_ << "notified " << id << "\n";
                return;
            } catch (const pulse::Retryable &) {
                continue;
            } catch (const pulse::Error &e) {
                out_ << "notify " << kind(e) << "\n";
                return;
            }
        }
        out_ << "notify retryable\n";
    }
};

int main() {
    try {
        Digest d(parse(std::cin));
        std::cout << d.run();
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    return 0;
}
