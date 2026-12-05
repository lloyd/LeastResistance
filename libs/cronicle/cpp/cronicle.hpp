// cronicle: bookable resources on the Cronicle calendar. See cronicle.md.
#pragma once

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace cronicle {

struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct Invalid : Error {
    using Error::Error;
};
struct NotFound : Error {
    using Error::Error;
};
struct Conflict : Error {
    using Error::Error;
};
struct Blocked : Error {
    using Error::Error;
};
struct Outside : Error {
    using Error::Error;
};
struct Refused : Error {
    using Error::Error;
};

// A day of the Cronicle calendar; month 14 is the fold.
struct Date {
    std::int64_t year = 1, month = 1, day = 1;
};

// One booking of a resource, from start up to stop.
struct Booking {
    std::int64_t id = 0;
    std::string resource;
    std::int64_t start = 0, stop = 0;
    std::string who;
};

namespace detail {

inline constexpr std::int64_t kDay = 1000;
inline constexpr std::int64_t kMaxYear = 9999;
inline constexpr std::int64_t kPage = 20;
inline constexpr std::int64_t kSearchDays = 100;

inline constexpr bool is_long(std::int64_t y) { return y % 6 == 0 && y % 90 != 0; }
inline constexpr std::int64_t month_len(std::int64_t y, std::int64_t m) { return m <= 13 ? 28 : (is_long(y) ? 2 : 1); }
inline constexpr std::int64_t before_year(std::int64_t y) {
    std::int64_t n = y - 1;
    return 365 * n + n / 6 - n / 90;
}

inline constexpr std::int64_t kTotalDays = before_year(kMaxYear + 1);
inline constexpr std::int64_t kMaxStamp = kTotalDays * kDay;

using Key = std::tuple<std::int64_t, std::int64_t, std::int64_t>;

struct Resource {
    std::int64_t open = 0, close = 0, tries = 0;
    std::set<std::int64_t> rest;
    std::vector<std::pair<std::int64_t, std::int64_t>> blackouts;
    std::vector<std::int64_t> flaky;
};

inline bool ok_date(const Date &d) {
    return d.year >= 1 && d.year <= kMaxYear && d.month >= 1 && d.month <= 14 && d.day >= 1 && d.day <= month_len(d.year, d.month);
}

inline Date check_date(const Date &d) {
    if (!ok_date(d)) throw Invalid("bad date");
    return d;
}

inline std::int64_t number(const Date &d) { return before_year(d.year) + (d.month - 1) * 28 + d.day - 1; }

inline Date of_number(std::int64_t n) {
    if (n < 0 || n >= kTotalDays) throw Invalid("day outside the calendar");
    std::int64_t y = n / 365 + 1;
    while (before_year(y) > n) y--;
    std::int64_t r = n - before_year(y);
    return Date{y, r / 28 + 1, r % 28 + 1};
}

inline std::int64_t weekday_of(const Date &d) { return (364 * (d.year - 1) + (d.month - 1) * 28 + d.day - 1) % 9; }

inline void check_name(const std::string &s) {
    bool ok = !s.empty() && s.size() <= 16 &&
              std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
    if (!ok) throw Invalid("bad name " + s);
}

inline void check_range(std::int64_t v, std::int64_t lo, std::int64_t hi, const char *what) {
    if (v < lo || v > hi) throw Invalid(std::string("bad ") + what + " " + std::to_string(v));
}

inline void check_stamp(std::int64_t s) { check_range(s, 0, kMaxStamp - 1, "stamp"); }

inline void check_span(std::int64_t start, std::int64_t stop) {
    check_stamp(start);
    check_range(stop, start + 1, kMaxStamp, "stop");
}

inline bool digits(const std::string &s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

inline Date parse_date(const std::string &t) {
    auto a = t.find('.');
    auto b = a == std::string::npos ? a : t.find('.', a + 1);
    if (b == std::string::npos || t.find('.', b + 1) != std::string::npos) throw Invalid("bad date " + t);
    std::string y = t.substr(0, a), m = t.substr(a + 1, b - a - 1), d = t.substr(b + 1);
    if (!digits(y) || y.size() > 4 || y[0] == '0' || m.size() != 2 || !digits(m) || d.size() != 2 || !digits(d))
        throw Invalid("bad date " + t);
    return check_date(Date{std::stoll(y), std::stoll(m), std::stoll(d)});
}

inline std::string pad2(std::int64_t v) { return (v < 10 ? "0" : "") + std::to_string(v); }

inline std::string format_date(const Date &d) { return std::to_string(d.year) + "." + pad2(d.month) + "." + pad2(d.day); }

inline std::int64_t parse_time(const std::string &t, bool allow_end) {
    if (t.size() != 5 || t[2] != ':' || !digits(t.substr(0, 2)) || !digits(t.substr(3, 2))) throw Invalid("bad time " + t);
    std::int64_t h = std::stoll(t.substr(0, 2)), m = std::stoll(t.substr(3, 2));
    if (allow_end && h == 20 && m == 0) return kDay;
    if (h > 19 || m > 49) throw Invalid("bad time " + t);
    return h * 50 + m;
}

inline std::string format_time(std::int64_t m) { return pad2(m / 50) + ":" + pad2(m % 50); }

inline std::string holiday_text(const Key &k) {
    auto [y, m, d] = k;
    return y == 0 ? pad2(m) + "." + pad2(d) : format_date(Date{y, m, d});
}

// The first day on or after day n that a rule picks, or kTotalDays.
inline std::int64_t first_on(char kind, std::int64_t arg, std::int64_t n) {
    if (n >= kTotalDays) return kTotalDays;
    Date d = of_number(n);
    if (kind == 'e') return n;
    if (kind == 'f') return d.month == 14 ? n : before_year(d.year) + 364;
    if (kind == 'm') {
        if (d.month <= 13 && d.day <= arg) return n + arg - d.day;
        if (d.month <= 12) return before_year(d.year) + d.month * 28 + arg - 1;
        return std::min(before_year(d.year + 1) + arg - 1, kTotalDays);
    }
    for (; n < kTotalDays; n++) {
        Date e = of_number(n);
        if (e.month <= 13 && weekday_of(e) == arg) return n;
    }
    return n;
}

}  // namespace detail

class Client {
  private:
    std::int64_t next_ = 1;
    std::map<detail::Key, std::string> holidays_;
    std::map<std::string, detail::Resource> res_;
    std::map<std::int64_t, Booking> bookings_;
    std::string save_;
    std::int64_t calls_ = 0;

    std::vector<Booking> of(const std::string &name) const {
        std::vector<Booking> v;
        for (const auto &kv : bookings_)
            if (kv.second.resource == name) v.push_back(kv.second);
        std::sort(v.begin(), v.end(), [](const Booking &a, const Booking &b) { return std::tie(a.start, a.id) < std::tie(b.start, b.id); });
        return v;
    }

    std::string dump() const {
        std::string out = "next " + std::to_string(next_) + "\n";
        std::vector<std::string> hol;
        for (const auto &[k, v] : holidays_) hol.push_back("holiday " + detail::holiday_text(k) + " " + v + "\n");
        std::sort(hol.begin(), hol.end());
        for (const auto &h : hol) out += h;
        for (const auto &[name, r] : res_) {
            out += "resource " + name + " " + std::to_string(r.open) + " " + std::to_string(r.close);
            for (auto w : r.rest) out += " " + std::to_string(w);
            out += "\n";
            auto bl = r.blackouts;
            std::sort(bl.begin(), bl.end());
            for (const auto &[a, b] : bl) out += "blackout " + name + " " + std::to_string(a) + " " + std::to_string(b) + "\n";
            auto fl = r.flaky;
            std::sort(fl.begin(), fl.end());
            for (auto x : fl) out += "flaky " + name + " " + std::to_string(x) + "\n";
            if (r.tries != 0) out += "tries " + name + " " + std::to_string(r.tries) + "\n";
            for (const auto &b : of(name))
                out += "booking " + std::to_string(b.id) + " " + name + " " + std::to_string(b.start) + " " + std::to_string(b.stop) + " " + b.who + "\n";
        }
        return out;
    }

    void save() const {
        if (!save_.empty()) std::ofstream(save_) << dump() << "calls " << calls_ << "\n";
    }

    template <class F>
    auto run(F f) {
        calls_++;
        try {
            auto r = f();
            save();
            return r;
        } catch (...) {
            save();
            throw;
        }
    }

    detail::Resource &resource(const std::string &name) {
        auto it = res_.find(name);
        if (it == res_.end()) throw NotFound("no resource " + name);
        return it->second;
    }

    const std::string *holiday_of(const Date &d) const {
        auto it = holidays_.find({d.year, d.month, d.day});
        if (it == holidays_.end()) it = holidays_.find({0, d.month, d.day});
        return it == holidays_.end() ? nullptr : &it->second;
    }

    bool closed(const detail::Resource &r, const Date &d) const {
        return (d.month <= 13 && r.rest.count(detail::weekday_of(d)) > 0) || holiday_of(d) != nullptr;
    }

    // The blocked and conflict checks of a booking, ignoring booking skip.
    void screen(const std::string &name, std::int64_t start, std::int64_t stop, std::int64_t skip) const {
        const auto &r = res_.at(name);
        std::int64_t day = start / detail::kDay;
        if ((stop - 1) / detail::kDay != day || start - day * detail::kDay < r.open || stop - day * detail::kDay > r.close)
            throw Blocked("outside opening hours");
        if (closed(r, detail::of_number(day))) throw Blocked("closed that day");
        for (const auto &[a, b] : r.blackouts)
            if (a < stop && start < b) throw Blocked("blacked out");
        for (const auto &kv : bookings_) {
            const auto &b = kv.second;
            if (b.id != skip && b.resource == name && b.start < stop && start < b.stop) throw Conflict("overlaps a booking");
        }
    }

    void commit(const std::string &name) {
        auto &r = resource(name);
        r.tries++;
        if (std::find(r.flaky.begin(), r.flaky.end(), r.tries) != r.flaky.end()) throw Refused("the store refused the write");
    }

    std::vector<std::pair<std::int64_t, std::int64_t>> windows(const std::string &name, std::int64_t day) const {
        const auto &r = res_.at(name);
        std::int64_t lo = day * detail::kDay + r.open, hi = day * detail::kDay + r.close;
        std::vector<std::pair<std::int64_t, std::int64_t>> busy;
        auto add = [&](std::int64_t a, std::int64_t b) {
            if (a < hi && lo < b) busy.emplace_back(std::max(a, lo), std::min(b, hi));
        };
        for (const auto &kv : bookings_)
            if (kv.second.resource == name) add(kv.second.start, kv.second.stop);
        for (const auto &[a, b] : r.blackouts) add(a, b);
        std::sort(busy.begin(), busy.end());
        std::vector<std::pair<std::int64_t, std::int64_t>> out;
        std::int64_t at = lo;
        for (const auto &[a, b] : busy) {
            if (a > at) out.emplace_back(at, a);
            at = std::max(at, b);
        }
        if (at < hi) out.emplace_back(at, hi);
        return out;
    }

    static void check_hours(std::int64_t opens, std::int64_t closes) {
        detail::check_range(opens, 0, detail::kDay - 1, "opening");
        detail::check_range(closes, opens + 1, detail::kDay, "closing");
    }

  public:
    Client(const std::string &text, std::string save) : save_(std::move(save)) {
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream ls(line);
            std::vector<std::string> f;
            for (std::string w; ls >> w;) f.push_back(w);
            if (f.empty()) continue;
            auto n = [](const std::string &s) { return static_cast<std::int64_t>(std::strtoll(s.c_str(), nullptr, 10)); };
            detail::Resource *r = nullptr;
            if (f.size() > 1) {
                auto it = res_.find(f[1]);
                if (it != res_.end()) r = &it->second;
            }
            if (f[0] == "next" && f.size() == 2) {
                next_ = n(f[1]);
            } else if (f[0] == "holiday" && f.size() == 3) {
                std::vector<std::int64_t> p;
                std::istringstream ks(f[1]);
                for (std::string x; std::getline(ks, x, '.');) p.push_back(n(x));
                if (p.size() == 2) holidays_[{0, p[0], p[1]}] = f[2];
                else if (p.size() == 3) holidays_[{p[0], p[1], p[2]}] = f[2];
            } else if (f[0] == "resource" && f.size() >= 4) {
                detail::Resource nr;
                nr.open = n(f[2]);
                nr.close = n(f[3]);
                for (std::size_t i = 4; i < f.size(); i++) nr.rest.insert(n(f[i]));
                res_[f[1]] = nr;
            } else if (f[0] == "blackout" && r && f.size() == 4) {
                r->blackouts.emplace_back(n(f[2]), n(f[3]));
            } else if (f[0] == "flaky" && r && f.size() == 3) {
                r->flaky.push_back(n(f[2]));
            } else if (f[0] == "tries" && r && f.size() == 3) {
                r->tries = n(f[2]);
            } else if (f[0] == "booking" && f.size() == 6) {
                bookings_[n(f[1])] = Booking{n(f[1]), f[2], n(f[3]), n(f[4]), f[5]};
            }
        }
    }

    // The date, if it exists.
    Date @@cr_date(«std::int64_t year, std::int64_t month, std::int64_t day») {
        return run([&] { return detail::check_date(Date{year, month, day}); });
    }

    // Parses Y.MM.DD text.
    Date @@cr_parse_date(«const std::string &text») {
        return run([&] { return detail::parse_date(text); });
    }

    // The Y.MM.DD text of a date.
    std::string @@cr_format_date(«const Date &date») {
        return run([&] { return detail::format_date(detail::check_date(date)); });
    }

    // The date's day number.
    std::int64_t @@cr_day_number(«const Date &date») {
        return run([&] { return detail::number(detail::check_date(date)); });
    }

    // The date with a day number.
    Date @@cr_date_of(«std::int64_t day») {
        return run([&] { return detail::of_number(day); });
    }

    // The weekday, 0 to 8.
    std::int64_t @@cr_weekday(«const Date &date») {
        return run([&] {
            Date d = detail::check_date(date);
            if (d.month == 14) throw Outside("fold days are outside the week");
            return detail::weekday_of(d);
        });
    }

    // The date days later.
    Date @@cr_add_days(«const Date &date, std::int64_t days») {
        return run([&] {
            Date d = detail::check_date(date);
            detail::check_range(days, -detail::kTotalDays, detail::kTotalDays, "days");
            return detail::of_number(detail::number(d) + days);
        });
    }

    // The same day months later.
    Date @@cr_add_months(«const Date &date, std::int64_t months») {
        return run([&] {
            Date d = detail::check_date(date);
            if (d.month == 14 || months < -13 * detail::kMaxYear || months > 13 * detail::kMaxYear) throw Invalid("cannot add months");
            std::int64_t m = (d.year - 1) * 13 + d.month - 1 + months;
            if (m < 0 || m >= 13 * detail::kMaxYear) throw Invalid("result is outside the calendar");
            return Date{m / 13 + 1, m % 13 + 1, d.day};
        });
    }

    // The day number of last minus that of first.
    std::int64_t @@cr_days_between(«const Date &first, const Date &last») {
        return run([&] {
            Date a = detail::check_date(first);
            return detail::number(detail::check_date(last)) - detail::number(a);
        });
    }

    // The number of days in a month; month 14 is the fold.
    std::int64_t @@cr_month_length(«std::int64_t year, std::int64_t month») {
        return run([&] {
            detail::check_range(year, 1, detail::kMaxYear, "year");
            detail::check_range(month, 1, 14, "month");
            return detail::month_len(year, month);
        });
    }

    // The number of days in a year.
    std::int64_t @@cr_year_length(«std::int64_t year») {
        return run([&] {
            detail::check_range(year, 1, detail::kMaxYear, "year");
            return static_cast<std::int64_t>(detail::is_long(year) ? 366 : 365);
        });
    }

    // The first date on or after date with the weekday.
    Date @@cr_next_weekday(«const Date &date, std::int64_t weekday») {
        return run([&] {
            Date d = detail::check_date(date);
            detail::check_range(weekday, 0, 8, "weekday");
            return detail::of_number(detail::first_on('w', weekday, detail::number(d)));
        });
    }

    // Parses HH:MM text into a minute; 20:00 is 1000.
    std::int64_t @@cr_parse_time(«const std::string &text») {
        return run([&] { return detail::parse_time(text, true); });
    }

    // The HH:MM text of a minute from 0 to 1000.
    std::string @@cr_format_time(«std::int64_t minute») {
        return run([&] {
            detail::check_range(minute, 0, detail::kDay, "minute");
            return detail::format_time(minute);
        });
    }

    // The stamp of a minute on a date.
    std::int64_t @@cr_stamp(«const Date &date, std::int64_t minute») {
        return run([&] {
            Date d = detail::check_date(date);
            detail::check_range(minute, 0, detail::kDay - 1, "minute");
            return detail::number(d) * detail::kDay + minute;
        });
    }

    // The date a stamp falls on.
    Date @@cr_stamp_date(«std::int64_t stamp») {
        return run([&] {
            detail::check_stamp(stamp);
            return detail::of_number(stamp / detail::kDay);
        });
    }

    // The Y.MM.DD@HH:MM text of a stamp.
    std::string @@cr_format_stamp(«std::int64_t stamp») {
        return run([&] {
            detail::check_stamp(stamp);
            return detail::format_date(detail::of_number(stamp / detail::kDay)) + "@" + detail::format_time(stamp % detail::kDay);
        });
    }

    // Parses Y.MM.DD@HH:MM text into a stamp.
    std::int64_t @@cr_parse_stamp(«const std::string &text») {
        return run([&] {
            auto at = text.find('@');
            if (at == std::string::npos || text.find('@', at + 1) != std::string::npos) throw Invalid("bad stamp " + text);
            Date d = detail::parse_date(text.substr(0, at));
            return detail::number(d) * detail::kDay + detail::parse_time(text.substr(at + 1), false);
        });
    }

    // The first count dates on or after first that a rule picks.
    std::vector<Date> @@cr_occurrences(«const std::string &rule, const Date &first, std::int64_t count») {
        return run([&] {
            std::vector<std::string> f;
            std::size_t at = 0;
            for (;;) {
                auto sp = rule.find(' ', at);
                f.push_back(rule.substr(at, sp == std::string::npos ? std::string::npos : sp - at));
                if (sp == std::string::npos) break;
                at = sp + 1;
            }
            Date d = detail::check_date(first);
            detail::check_range(count, 1, 100, "count");
            std::int64_t arg = -1;
            if (f.size() == 2 && detail::digits(f[1]) && f[1].size() <= 4 && (f[1] == "0" || f[1][0] != '0')) arg = std::stoll(f[1]);
            char kind = 0;
            if (f.size() == 1 && f[0] == "fold") kind = 'f';
            if (f[0] == "every" && arg >= 1 && arg <= 400) kind = 'e';
            if (f[0] == "weekday" && arg >= 0 && arg <= 8) kind = 'w';
            if (f[0] == "monthday" && arg >= 1 && arg <= 28) kind = 'm';
            if (!kind) throw Invalid("bad rule " + rule);
            std::vector<Date> out;
            std::int64_t n = detail::first_on(kind, arg, detail::number(d));
            while (static_cast<std::int64_t>(out.size()) < count && n < detail::kTotalDays) {
                out.push_back(detail::of_number(n));
                n = kind == 'e' ? n + arg : detail::first_on(kind, arg, n + 1);
            }
            return out;
        });
    }

    // The name of the holiday on a date.
    std::string @@cr_holiday(«const Date &date») {
        return run([&] {
            const std::string *name = holiday_of(detail::check_date(date));
            if (!name) throw NotFound("no holiday that day");
            return *name;
        });
    }

    // Every holiday in a year, in date order.
    std::vector<std::pair<Date, std::string>> @@cr_holidays(«std::int64_t year») {
        return run([&] {
            detail::check_range(year, 1, detail::kMaxYear, "year");
            std::vector<std::pair<Date, std::string>> out;
            for (std::int64_t m = 1; m <= 14; m++) {
                for (std::int64_t d = 1; d <= detail::month_len(year, m); d++) {
                    Date date{year, m, d};
                    if (const std::string *name = holiday_of(date)) out.emplace_back(date, *name);
                }
            }
            return out;
        });
    }

    // Makes a date a holiday.
    void @@cr_add_holiday(«const Date &date, const std::string &name») {
        run([&] {
            Date d = detail::check_date(date);
            detail::check_name(name);
            if (holiday_of(d)) throw Conflict("already a holiday");
            holidays_[{d.year, d.month, d.day}] = name;
            return 0;
        });
    }

    // Adds a resource with no rest days.
    void @@cr_add_resource(«const std::string &name, std::int64_t opens, std::int64_t closes») {
        run([&] {
            detail::check_name(name);
            check_hours(opens, closes);
            if (res_.count(name)) throw Conflict("resource " + name + " exists");
            detail::Resource r;
            r.open = opens;
            r.close = closes;
            res_[name] = r;
            return 0;
        });
    }

    // Every resource name, ascending.
    std::vector<std::string> @@cr_resources() {
        return run([&] {
            std::vector<std::string> out;
            for (const auto &kv : res_) out.push_back(kv.first);
            return out;
        });
    }

    // A resource's opening and closing minute.
    std::pair<std::int64_t, std::int64_t> @@cr_hours(«const std::string &name») {
        return run([&] {
            detail::check_name(name);
            const auto &r = resource(name);
            return std::make_pair(r.open, r.close);
        });
    }

    // Changes a resource's opening hours.
    void @@cr_set_hours(«const std::string &name, std::int64_t opens, std::int64_t closes») {
        run([&] {
            detail::check_name(name);
            check_hours(opens, closes);
            auto &r = resource(name);
            for (const auto &kv : bookings_) {
                const auto &b = kv.second;
                std::int64_t day = b.start / detail::kDay;
                if (b.resource == name && (b.start - day * detail::kDay < opens || b.stop - day * detail::kDay > closes))
                    throw Conflict("a booking falls outside the new hours");
            }
            r.open = opens;
            r.close = closes;
            return 0;
        });
    }

    // A resource's rest weekdays, ascending.
    std::vector<std::int64_t> @@cr_rest_days(«const std::string &name») {
        return run([&] {
            detail::check_name(name);
            const auto &r = resource(name);
            return std::vector<std::int64_t>(r.rest.begin(), r.rest.end());
        });
    }

    // Makes a weekday a rest day or a working day.
    void @@cr_set_rest(«const std::string &name, std::int64_t weekday, bool resting») {
        run([&] {
            detail::check_name(name);
            detail::check_range(weekday, 0, 8, "weekday");
            auto &r = resource(name);
            if (resting) r.rest.insert(weekday);
            else r.rest.erase(weekday);
            return 0;
        });
    }

    // Removes a resource that has no bookings.
    void @@cr_remove_resource(«const std::string &name») {
        run([&] {
            detail::check_name(name);
            resource(name);
            if (!of(name).empty()) throw Conflict("resource " + name + " has bookings");
            res_.erase(name);
            return 0;
        });
    }

    // Blacks out a resource from since up to till.
    void @@cr_add_blackout(«const std::string &resource, std::int64_t since, std::int64_t till») {
        run([&] {
            detail::check_name(resource);
            detail::check_span(since, till);
            auto &r = this->resource(resource);
            for (const auto &[a, b] : r.blackouts)
                if (a < till && since < b) throw Conflict("overlaps a blackout");
            for (const auto &b : of(resource))
                if (b.start < till && since < b.stop) throw Conflict("overlaps a booking");
            r.blackouts.emplace_back(since, till);
            return 0;
        });
    }

    // A resource's blackouts, ascending.
    std::vector<std::pair<std::int64_t, std::int64_t>> @@cr_blackouts(«const std::string &resource») {
        return run([&] {
            detail::check_name(resource);
            auto v = this->resource(resource).blackouts;
            std::sort(v.begin(), v.end());
            return v;
        });
    }

    // Removes the blackout that starts at since.
    void @@cr_lift_blackout(«const std::string &resource, std::int64_t since») {
        run([&] {
            detail::check_name(resource);
            detail::check_stamp(since);
            auto &bl = this->resource(resource).blackouts;
            auto it = std::find_if(bl.begin(), bl.end(), [&](const auto &s) { return s.first == since; });
            if (it == bl.end()) throw NotFound("no blackout starts there");
            bl.erase(it);
            return 0;
        });
    }

    // Books a resource from start up to stop and returns the new id.
    std::int64_t @@cr_book(«const std::string &resource, std::int64_t start, std::int64_t stop, const std::string &who») {
        return run([&] {
            detail::check_name(resource);
            detail::check_span(start, stop);
            detail::check_name(who);
            this->resource(resource);
            screen(resource, start, stop, 0);
            commit(resource);
            std::int64_t id = next_++;
            bookings_[id] = Booking{id, resource, start, stop, who};
            return id;
        });
    }

    // Removes a booking.
    void @@cr_cancel(«std::int64_t id») {
        run([&] {
            detail::check_range(id, 1, INT64_MAX, "id");
            if (!bookings_.erase(id)) throw NotFound("no booking " + std::to_string(id));
            return 0;
        });
    }

    // The booking with an id.
    Booking @@cr_booking(«std::int64_t id») {
        return run([&] {
            detail::check_range(id, 1, INT64_MAX, "id");
            auto it = bookings_.find(id);
            if (it == bookings_.end()) throw NotFound("no booking " + std::to_string(id));
            return it->second;
        });
    }

    // Up to limit bookings starting from since up to till, ascending.
    std::vector<Booking> @@cr_bookings(«const std::string &resource, std::int64_t since, std::int64_t till, std::int64_t limit») {
        return run([&] {
            detail::check_name(resource);
            detail::check_range(since, 0, detail::kMaxStamp, "since");
            detail::check_range(till, since, detail::kMaxStamp, "till");
            detail::check_range(limit, 1, detail::kPage, "limit");
            this->resource(resource);
            std::vector<Booking> out;
            for (const auto &b : of(resource))
                if (b.start >= since && b.start < till && static_cast<std::int64_t>(out.size()) < limit) out.push_back(b);
            return out;
        });
    }

    // Runs the checks of booking a span without writing anything.
    void @@cr_check(«const std::string &resource, std::int64_t start, std::int64_t stop») {
        run([&] {
            detail::check_name(resource);
            detail::check_span(start, stop);
            this->resource(resource);
            screen(resource, start, stop, 0);
            return 0;
        });
    }

    // The free windows of a resource on a date.
    std::vector<std::pair<std::int64_t, std::int64_t>> @@cr_free_windows(«const std::string &resource, const Date &date») {
        return run([&] {
            detail::check_name(resource);
            Date d = detail::check_date(date);
            if (closed(this->resource(resource), d)) throw Blocked("closed that day");
            return windows(resource, detail::number(d));
        });
    }

    // The earliest stamp from since where length minutes would fit.
    std::int64_t @@cr_first_fit(«const std::string &resource, std::int64_t since, std::int64_t length») {
        return run([&] {
            detail::check_name(resource);
            detail::check_stamp(since);
            detail::check_range(length, 1, detail::kDay, "length");
            const auto &r = this->resource(resource);
            std::int64_t first = since / detail::kDay;
            for (std::int64_t day = first; day < first + detail::kSearchDays && day < detail::kTotalDays; day++) {
                if (closed(r, detail::of_number(day))) continue;
                for (const auto &[a, b] : windows(resource, day)) {
                    std::int64_t s = std::max(a, since);
                    if (b - s >= length) return s;
                }
            }
            throw NotFound("no room within the search horizon");
        });
    }

    // Moves a booking to a new start, keeping its length.
    void @@cr_move(«std::int64_t id, std::int64_t start») {
        run([&] {
            detail::check_range(id, 1, INT64_MAX, "id");
            detail::check_stamp(start);
            auto it = bookings_.find(id);
            if (it == bookings_.end()) throw NotFound("no booking " + std::to_string(id));
            std::int64_t stop = start + it->second.stop - it->second.start;
            screen(it->second.resource, start, stop, id);
            commit(it->second.resource);
            it->second.start = start;
            it->second.stop = stop;
            return 0;
        });
    }
};

// Loads the store. Not counted as a call.
inline Client connect() {
    std::ifstream in("cronicle_fixture.txt");
    std::stringstream ss;
    ss << in.rdbuf();
    return Client(ss.str(), "cronicle_state.txt");
}

}  // namespace cronicle
