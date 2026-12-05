#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr std::size_t kTopErrors = 3;
constexpr std::array<std::string_view, 4> kLevels{"DEBUG", "INFO", "WARN", "ERROR"};

enum Level : int { kDebug = 0, kInfo = 1, kWarn = 2, kError = 3 };

std::optional<Level> parse_level(std::string_view s) {
    for (std::size_t i = 0; i < kLevels.size(); ++i) {
        if (kLevels[i] == s) return static_cast<Level>(i);
    }
    return std::nullopt;
}

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_lower(char c) { return c >= 'a' && c <= 'z'; }

std::optional<std::int64_t> parse_digits(std::string_view s, std::size_t max_len) {
    if (s.empty() || s.size() > max_len || !std::all_of(s.begin(), s.end(), is_digit)) return std::nullopt;
    std::int64_t v = 0;
    for (char c : s) v = v * 10 + (c - '0');
    return v;
}

std::optional<std::int64_t> parse_number(std::string_view s) { return parse_digits(s, 9); }

bool is_service(std::string_view s) {
    if (s.empty() || !is_lower(s.front())) return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return is_lower(c) || is_digit(c) || c == '-'; });
}

bool is_request(std::string_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) {
        return is_lower(c) || (c >= 'A' && c <= 'Z') || is_digit(c) || c == '-';
    });
}

std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        std::size_t at = s.find(sep, start);
        parts.emplace_back(s.substr(start, at == std::string_view::npos ? std::string_view::npos : at - start));
        if (at == std::string_view::npos) return parts;
        start = at + 1;
    }
}

struct Record {
    std::int64_t ts = 0;
    Level level = kInfo;
    std::string service;
    std::int64_t latency = 0;
    std::string message;
    std::optional<std::string> request;
};

// Splits a logfmt line into its pairs, or nothing for a malformed line.
std::optional<std::map<std::string, std::string>> parse_pairs(std::string_view line) {
    std::map<std::string, std::string> pairs;
    std::size_t i = 0;
    while (i < line.size()) {
        std::size_t key_end = i;
        while (key_end < line.size() && is_lower(line[key_end])) ++key_end;
        if (key_end == i || key_end == line.size() || line[key_end] != '=') return std::nullopt;
        std::string key(line.substr(i, key_end - i));
        if (pairs.contains(key)) return std::nullopt;
        i = key_end + 1;
        std::string value;
        if (i < line.size() && line[i] == '"') {
            for (++i;; ++i) {
                if (i >= line.size()) return std::nullopt;
                char c = line[i];
                if (c == '"') break;
                if (c == '\\') {
                    if (i + 1 >= line.size() || (line[i + 1] != '"' && line[i + 1] != '\\')) return std::nullopt;
                    c = line[++i];
                }
                value += c;
            }
            ++i;
        } else {
            while (i < line.size() && line[i] != ' ' && line[i] != '"' && line[i] != '=') value += line[i++];
            if (value.empty()) return std::nullopt;
        }
        pairs.emplace(std::move(key), std::move(value));
        if (i < line.size()) {
            if (line[i] != ' ') return std::nullopt;
            while (i < line.size() && line[i] == ' ') ++i;
        }
    }
    return pairs;
}

std::optional<Record> parse_record(std::string_view line) {
    auto pairs = parse_pairs(line);
    if (!pairs) return std::nullopt;
    auto get = [&](const char *key) -> const std::string * {
        auto it = pairs->find(key);
        return it == pairs->end() ? nullptr : &it->second;
    };
    const std::string *ts = get("ts");
    const std::string *level = get("level");
    const std::string *svc = get("svc");
    const std::string *lat = get("lat");
    if (!ts || !level || !svc || !lat) return std::nullopt;
    Record r;
    auto ts_value = parse_digits(*ts, 15);
    auto level_value = parse_level(*level);
    auto lat_value = parse_number(*lat);
    if (!ts_value || !level_value || !lat_value || !is_service(*svc)) return std::nullopt;
    r.ts = *ts_value;
    r.level = *level_value;
    r.service = *svc;
    r.latency = *lat_value;
    if (const std::string *msg = get("msg")) r.message = *msg;
    if (const std::string *req = get("req")) {
        if (!is_request(*req)) return std::nullopt;
        r.request = *req;
    }
    return r;
}

// Nearest rank: the smallest value with at least p% of the values at or below it.
std::int64_t percentile(const std::vector<std::int64_t> &sorted, std::int64_t p) {
    auto n = static_cast<std::int64_t>(sorted.size());
    std::int64_t rank = std::max<std::int64_t>(1, (p * n + 99) / 100);
    return sorted[static_cast<std::size_t>(rank - 1)];
}

class ServiceStats {
  public:
    void add(const Record &r) {
        if (latencies_.empty()) first_ = last_ = r.ts;
        first_ = std::min(first_, r.ts);
        last_ = std::max(last_, r.ts);
        latencies_.push_back(r.latency);
        total_ += r.latency;
        ++hist_[static_cast<std::size_t>((r.latency >= 10) + (r.latency >= 100) + (r.latency >= 1000))];
        if (r.level == kError) ++errors_;
        if (r.level == kWarn) ++warnings_;
    }

    void suppress() { ++suppressed_; }

    std::int64_t percentile_of(std::int64_t p) {
        sort();
        return percentile(latencies_, p);
    }

    std::string line(const std::string &name, const std::vector<std::int64_t> &pcts) {
        sort();
        auto n = static_cast<std::int64_t>(latencies_.size());
        std::ostringstream out;
        out << name << " n=" << n << " err=" << errors_ << " warn=" << warnings_;
        for (std::int64_t p : pcts) out << " p" << p << '=' << percentile(latencies_, p);
        // Half up at two decimals, in integers so that no float rounding creeps in.
        std::int64_t hundredths = (total_ * 200 + n) / (2 * n);
        std::string cents = std::to_string(hundredths % 100);
        if (cents.size() < 2) cents.insert(0, "0");
        out << " max=" << latencies_.back() << " mean=" << hundredths / 100 << '.' << cents
            << " supp=" << suppressed_ << " hist=" << hist_[0] << '/' << hist_[1] << '/' << hist_[2] << '/' << hist_[3]
            << " span=" << first_ << '-' << last_;
        return out.str();
    }

  private:
    void sort() {
        if (!sorted_) std::sort(latencies_.begin(), latencies_.end());
        sorted_ = true;
    }

    std::vector<std::int64_t> latencies_;
    bool sorted_ = false;
    std::int64_t total_ = 0, errors_ = 0, warnings_ = 0, suppressed_ = 0, first_ = 0, last_ = 0;
    std::array<std::int64_t, 4> hist_{};
};

struct Slo {
    std::int64_t target = 0;
    std::int64_t pct = 0;
};

struct Settings {
    std::int64_t slow = 1000;
    std::int64_t gap = 10;
    std::int64_t quiet = 0;
    std::int64_t burst_count = 3;
    std::int64_t burst_span = 60;
    std::vector<std::int64_t> pcts{50, 90, 99};
    Level min_level = kDebug;
    std::map<std::string, std::string> aliases;
    std::set<std::string> muted;
    std::map<std::string, Slo> slos;
};

// Alert and burst state lives here because it outlasts the statistics.
struct Tracker {
    std::deque<std::int64_t> recent;
    std::optional<std::int64_t> last_alert;
};

struct Trace {
    std::int64_t count = 0, first = 0, last = 0;
    std::set<std::string> services;
    bool failed = false;
};

class Aggregator {
  public:
    void feed(const std::string &line, int number) {
        if (line.find_first_not_of(" \t") == std::string::npos) return;
        if (previous_ && *previous_ == line) {
            ++duplicates_;
            return;
        }
        previous_ = line;
        if ((line.front() == ' ' || line.front() == '\t') && pending_) {
            std::size_t first = line.find_first_not_of(" \t");
            std::string text = line.substr(first, line.find_last_not_of(" \t") - first + 1);
            pending_->message += (pending_->message.empty() ? "" : " | ") + text;
            return;
        }
        complete_pending();
        if (line.front() == '#') {
            directive(line, number);
        } else if (auto r = parse_record(line)) {
            seen_record_ = true;
            pending_ = std::move(r);
        } else {
            bad_line(number);
        }
    }

    std::vector<std::string> finish() {
        complete_pending();
        if (window_ == 0) report_services();
        else if (current_) close_window();
        report_tail();
        std::ostringstream total;
        total << "total n=" << records_ << " bad=" << bad_ << " skipped=" << skipped_ << " dup=" << duplicates_;
        if (window_ > 0) total << " late=" << late_;
        out_.push_back(total.str());
        return std::move(out_);
    }

  private:
    // A record line is held back until no continuation line can follow it.
    void complete_pending() {
        if (pending_) {
            Record r = std::move(*pending_);
            pending_.reset();
            process(std::move(r));
        }
    }

    void close_window() {
        emit("window ", *current_ * window_, ' ', (*current_ + 1) * window_);
        report_services();
        stats_.clear();
    }

    template <typename... Parts> void emit(const Parts &...parts) {
        std::ostringstream line;
        (line << ... << parts);
        out_.push_back(line.str());
    }

    void bad_line(int number) {
        ++bad_;
        emit("bad ", number);
    }

    static std::optional<std::vector<std::int64_t>> numbers(const std::vector<std::string> &args, std::size_t count) {
        if (args.size() != count) return std::nullopt;
        std::vector<std::int64_t> values;
        for (const auto &a : args) {
            auto v = parse_number(a);
            if (!v) return std::nullopt;
            values.push_back(*v);
        }
        return values;
    }

    void directive(const std::string &line, int number) {
        std::vector<std::string> words = split(std::string_view(line).substr(1), ' ');
        std::string name = words.front();
        std::vector<std::string> args(words.begin() + 1, words.end());
        if (name == "window") {
            auto v = numbers(args, 1);
            if (!v || v->front() < 1 || window_ > 0 || seen_record_) bad_line(number);
            else window_ = v->front();
        } else if (name == "checkpoint" && args.empty()) {
            emit("checkpoint ", number, " n=", records_, " bad=", bad_);
        } else if (!apply(name, args)) {
            bad_line(number);
        }
    }

    bool apply(const std::string &name, const std::vector<std::string> &args) {
        if (name == "slow" || name == "gap" || name == "quiet") {
            auto v = numbers(args, 1);
            if (!v) return false;
            (name == "slow" ? settings_.slow : name == "gap" ? settings_.gap : settings_.quiet) = v->front();
        } else if (name == "pct") {
            auto v = numbers(args, args.size());
            if (!v || v->empty() || v->size() > 5) return false;
            for (std::size_t i = 0; i < v->size(); ++i) {
                if ((*v)[i] < 1 || (*v)[i] > 100 || (i > 0 && (*v)[i - 1] >= (*v)[i])) return false;
            }
            settings_.pcts = std::move(*v);
        } else if (name == "burst") {
            auto v = numbers(args, 2);
            if (!v || (*v)[0] < 1 || (*v)[1] < 1) return false;
            settings_.burst_count = (*v)[0];
            settings_.burst_span = (*v)[1];
        } else if (name == "minlevel") {
            auto level = args.size() == 1 ? parse_level(args[0]) : std::nullopt;
            if (!level) return false;
            settings_.min_level = *level;
        } else if (name == "alias") {
            if (args.size() != 2 || !is_service(args[0]) || !is_service(args[1])) return false;
            settings_.aliases[args[0]] = args[1];
        } else if (name == "mute" || name == "unmute") {
            if (args.size() != 1 || !is_service(args[0])) return false;
            if (name == "mute") settings_.muted.insert(args[0]);
            else settings_.muted.erase(args[0]);
        } else if (name == "slo") {
            if (args.size() != 3 || !is_service(args[0])) return false;
            auto v = numbers({args[1], args[2]}, 2);
            if (!v || (*v)[1] < 1 || (*v)[1] > 100) return false;
            settings_.slos[args[0]] = Slo{(*v)[0], (*v)[1]};
        } else {
            return false;
        }
        return true;
    }

    void process(Record r) {
        if (auto alias = settings_.aliases.find(r.service); alias != settings_.aliases.end()) {
            r.service = alias->second;
        }
        if (r.level < settings_.min_level) {
            ++skipped_;
            return;
        }
        if (window_ > 0) {
            std::int64_t index = r.ts / window_;
            if (current_ && index < *current_) {
                ++late_;
                emit("late ", r.ts, ' ', r.service);
                return;
            }
            if (current_ && index > *current_) close_window();
            current_ = index;
        }
        if (settings_.quiet > 0 && last_ts_ && r.ts - *last_ts_ >= settings_.quiet) {
            emit("quiet ", *last_ts_, ' ', r.ts);
        }
        last_ts_ = r.ts;
        ++records_;
        ServiceStats &stats = stats_[r.service];
        stats.add(r);
        ++level_counts_[static_cast<std::size_t>(r.level)];
        if (r.request) {
            Trace &t = traces_[*r.request];
            if (t.count == 0) t.first = t.last = r.ts;
            t.first = std::min(t.first, r.ts);
            t.last = std::max(t.last, r.ts);
            ++t.count;
            t.services.insert(r.service);
            t.failed = t.failed || r.level == kError;
        }
        if (r.latency >= settings_.slow) emit("slow ", r.ts, ' ', r.service, ' ', r.latency);
        if (r.level == kError) error(r, stats);
    }

    void error(const Record &r, ServiceStats &stats) {
        ++error_counts_[r.message];
        Tracker &t = trackers_[r.service];
        while (!t.recent.empty() && t.recent.front() <= r.ts - settings_.burst_span) t.recent.pop_front();
        t.recent.push_back(r.ts);
        if (static_cast<std::int64_t>(t.recent.size()) == settings_.burst_count) emit("burst ", r.ts, ' ', r.service);
        if (settings_.muted.contains(r.service)) return;
        if (t.last_alert && r.ts < *t.last_alert + settings_.gap) {
            stats.suppress();
            return;
        }
        t.last_alert = r.ts;
        if (r.message.empty()) emit("alert ", r.ts, ' ', r.service);
        else emit("alert ", r.ts, ' ', r.service, ": ", r.message);
    }

    void report_services() {
        for (auto &[name, stats] : stats_) out_.push_back(stats.line(name, settings_.pcts));
        for (const auto &[name, slo] : settings_.slos) {
            auto it = stats_.find(name);
            if (it == stats_.end()) continue;
            std::int64_t actual = it->second.percentile_of(slo.pct);
            emit("slo ", name, " p", slo.pct, '=', actual, " target=", slo.target, ' ',
                 actual <= slo.target ? "ok" : "breach");
        }
    }

    void report_tail() {
        emit("levels DEBUG=", level_counts_[0], " INFO=", level_counts_[1], " WARN=", level_counts_[2],
             " ERROR=", level_counts_[3]);
        std::vector<std::pair<std::string, std::int64_t>> top(error_counts_.begin(), error_counts_.end());
        std::stable_sort(top.begin(), top.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
        if (top.size() > kTopErrors) top.resize(kTopErrors);
        for (const auto &[message, count] : top) {
            std::string quoted;
            for (char c : message) {
                if (c == '\\' || c == '"') quoted += '\\';
                quoted += c;
            }
            emit("top ", count, " \"", quoted, '"');
        }
        for (const auto &[request, t] : traces_) {
            if (t.count < 2) continue;
            std::string joined;
            for (const auto &s : t.services) joined += (joined.empty() ? "" : ",") + s;
            emit("trace ", request, " n=", t.count, " span=", t.last - t.first, " svc=", joined, " status=",
                 t.failed ? "failed" : "ok");
        }
    }

    Settings settings_;
    std::map<std::string, ServiceStats> stats_;
    std::map<std::string, Tracker> trackers_;
    std::map<std::string, Trace> traces_;
    std::map<std::string, std::int64_t> error_counts_;
    std::array<std::int64_t, 4> level_counts_{};
    std::int64_t records_ = 0, bad_ = 0, skipped_ = 0, duplicates_ = 0;
    std::optional<std::int64_t> last_ts_;
    std::optional<std::string> previous_;
    std::optional<Record> pending_;
    bool seen_record_ = false;
    std::int64_t window_ = 0, late_ = 0;
    std::optional<std::int64_t> current_;
    std::vector<std::string> out_;
};

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    Aggregator aggregator;
    std::string line;
    int number = 0;
    while (std::getline(std::cin, line)) aggregator.feed(line, ++number);
    for (const auto &out : aggregator.finish()) std::cout << out << '\n';
    return 0;
}
