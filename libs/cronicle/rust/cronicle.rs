//! cronicle: bookable resources on the Cronicle calendar. See cronicle.md.
#![allow(dead_code)]

use std::collections::{BTreeMap, BTreeSet};
use std::fmt;

const FIXTURE: &str = "cronicle_fixture.txt";
const STATE: &str = "cronicle_state.txt";
const DAY: i64 = 1000;
const MAX_YEAR: i64 = 9999;
const PAGE: i64 = 20;
const SEARCH_DAYS: i64 = 100;
const TOTAL_DAYS: i64 = before_year(MAX_YEAR + 1);
const MAX_STAMP: i64 = TOTAL_DAYS * DAY;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Error {
    Invalid(String),
    NotFound(String),
    Conflict(String),
    Blocked(String),
    Outside(String),
    Refused(String),
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Error::Invalid(m) => write!(f, "invalid: {m}"),
            Error::NotFound(m) => write!(f, "not_found: {m}"),
            Error::Conflict(m) => write!(f, "conflict: {m}"),
            Error::Blocked(m) => write!(f, "blocked: {m}"),
            Error::Outside(m) => write!(f, "outside: {m}"),
            Error::Refused(m) => write!(f, "refused: {m}"),
        }
    }
}

impl std::error::Error for Error {}

/// A day of the Cronicle calendar; month 14 is the fold.
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct Date {
    pub year: i64,
    pub month: i64,
    pub day: i64,
}

/// One booking of a resource, from `start` up to `stop`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Booking {
    pub id: i64,
    pub resource: String,
    pub start: i64,
    pub stop: i64,
    pub who: String,
}

struct Resource {
    open: i64,
    close: i64,
    rest: BTreeSet<i64>,
    blackouts: Vec<(i64, i64)>,
    flaky: Vec<i64>,
    tries: i64,
}

pub struct Client {
    next: i64,
    holidays: BTreeMap<(i64, i64, i64), String>,
    res: BTreeMap<String, Resource>,
    bookings: BTreeMap<i64, Booking>,
    save: Option<&'static str>,
    calls: u64,
}

fn invalid(m: impl Into<String>) -> Error {
    Error::Invalid(m.into())
}

const fn is_long(y: i64) -> bool {
    y % 6 == 0 && y % 90 != 0
}

const fn month_len(y: i64, m: i64) -> i64 {
    if m <= 13 {
        28
    } else if is_long(y) {
        2
    } else {
        1
    }
}

const fn before_year(y: i64) -> i64 {
    let n = y - 1;
    365 * n + n.div_euclid(6) - n.div_euclid(90)
}

fn ok_date(d: Date) -> bool {
    (1..=MAX_YEAR).contains(&d.year) && (1..=14).contains(&d.month) && d.day >= 1 && d.day <= month_len(d.year, d.month)
}

fn check_date(d: Date) -> Result<Date, Error> {
    if ok_date(d) { Ok(d) } else { Err(invalid(format!("bad date {d:?}"))) }
}

fn number(d: Date) -> i64 {
    before_year(d.year) + (d.month - 1) * 28 + d.day - 1
}

fn of_number(n: i64) -> Result<Date, Error> {
    if !(0..TOTAL_DAYS).contains(&n) {
        return Err(invalid(format!("day {n} is outside the calendar")));
    }
    let mut y = n / 365 + 1;
    while before_year(y) > n {
        y -= 1;
    }
    let r = n - before_year(y);
    Ok(Date { year: y, month: r / 28 + 1, day: r % 28 + 1 })
}

fn must_date(n: i64) -> Date {
    of_number(n).unwrap_or(Date { year: 1, month: 1, day: 1 })
}

fn weekday_of(d: Date) -> i64 {
    (364 * (d.year - 1) + (d.month - 1) * 28 + d.day - 1) % 9
}

fn check_name(s: &str) -> Result<(), Error> {
    let ok = (1..=16).contains(&s.len()) && s.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_');
    if ok { Ok(()) } else { Err(invalid(format!("bad name {s:?}"))) }
}

fn check_range(v: i64, lo: i64, hi: i64, what: &str) -> Result<(), Error> {
    if v < lo || v > hi { Err(invalid(format!("bad {what} {v}"))) } else { Ok(()) }
}

fn check_stamp(s: i64) -> Result<(), Error> {
    check_range(s, 0, MAX_STAMP - 1, "stamp")
}

fn check_span(start: i64, stop: i64) -> Result<(), Error> {
    check_stamp(start)?;
    check_range(stop, start + 1, MAX_STAMP, "stop")
}

fn digits(s: &str) -> bool {
    !s.is_empty() && s.bytes().all(|b| b.is_ascii_digit())
}

fn parse_date(text: &str) -> Result<Date, Error> {
    let bad = || invalid(format!("bad date {text:?}"));
    let f: Vec<&str> = text.split('.').collect();
    if f.len() != 3 || !digits(f[0]) || f[0].len() > 4 || f[0].starts_with('0') {
        return Err(bad());
    }
    if f[1].len() != 2 || !digits(f[1]) || f[2].len() != 2 || !digits(f[2]) {
        return Err(bad());
    }
    let n = |s: &str| s.parse::<i64>().unwrap_or(0);
    check_date(Date { year: n(f[0]), month: n(f[1]), day: n(f[2]) })
}

fn format_date(d: Date) -> String {
    format!("{}.{:02}.{:02}", d.year, d.month, d.day)
}

fn parse_time(text: &str, allow_end: bool) -> Result<i64, Error> {
    let bad = || invalid(format!("bad time {text:?}"));
    let b = text.as_bytes();
    if b.len() != 5 || b[2] != b':' || !digits(&text[0..2]) || !digits(&text[3..5]) {
        return Err(bad());
    }
    let h: i64 = text[0..2].parse().map_err(|_| bad())?;
    let m: i64 = text[3..5].parse().map_err(|_| bad())?;
    if allow_end && h == 20 && m == 0 {
        return Ok(DAY);
    }
    if h > 19 || m > 49 {
        return Err(bad());
    }
    Ok(h * 50 + m)
}

fn format_time(m: i64) -> String {
    format!("{:02}:{:02}", m / 50, m % 50)
}

fn holiday_text(k: (i64, i64, i64)) -> String {
    if k.0 == 0 {
        format!("{:02}.{:02}", k.1, k.2)
    } else {
        format_date(Date { year: k.0, month: k.1, day: k.2 })
    }
}

fn num(s: &str) -> i64 {
    s.parse().unwrap_or(0)
}

/// The first day on or after day n that a rule picks, or TOTAL_DAYS.
fn first_on(kind: &str, arg: i64, mut n: i64) -> i64 {
    if n >= TOTAL_DAYS {
        return TOTAL_DAYS;
    }
    let d = must_date(n);
    match kind {
        "every" => n,
        "fold" => {
            if d.month == 14 {
                n
            } else {
                before_year(d.year) + 364
            }
        }
        "monthday" => {
            if d.month <= 13 && d.day <= arg {
                n + arg - d.day
            } else if d.month <= 12 {
                before_year(d.year) + d.month * 28 + arg - 1
            } else {
                (before_year(d.year + 1) + arg - 1).min(TOTAL_DAYS)
            }
        }
        _ => {
            while n < TOTAL_DAYS {
                let e = must_date(n);
                if e.month <= 13 && weekday_of(e) == arg {
                    return n;
                }
                n += 1;
            }
            n
        }
    }
}

fn parse(text: &str) -> Client {
    let mut c = Client {
        next: 1,
        holidays: BTreeMap::new(),
        res: BTreeMap::new(),
        bookings: BTreeMap::new(),
        save: None,
        calls: 0,
    };
    for line in text.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        match f.as_slice() {
            ["next", n] => c.next = num(n),
            ["holiday", key, name] => {
                let p: Vec<i64> = key.split('.').map(num).collect();
                let k = match p.as_slice() {
                    [m, d] => (0, *m, *d),
                    [y, m, d] => (*y, *m, *d),
                    _ => continue,
                };
                c.holidays.insert(k, name.to_string());
            }
            ["resource", name, open, close, rest @ ..] => {
                let r = Resource {
                    open: num(open),
                    close: num(close),
                    rest: rest.iter().map(|w| num(w)).collect(),
                    blackouts: Vec::new(),
                    flaky: Vec::new(),
                    tries: 0,
                };
                c.res.insert(name.to_string(), r);
            }
            ["blackout", name, a, b] => {
                if let Some(r) = c.res.get_mut(*name) {
                    r.blackouts.push((num(a), num(b)));
                }
            }
            ["flaky", name, n] => {
                if let Some(r) = c.res.get_mut(*name) {
                    r.flaky.push(num(n));
                }
            }
            ["tries", name, n] => {
                if let Some(r) = c.res.get_mut(*name) {
                    r.tries = num(n);
                }
            }
            ["booking", id, name, start, stop, who] => {
                let b = Booking { id: num(id), resource: name.to_string(), start: num(start), stop: num(stop), who: who.to_string() };
                c.bookings.insert(b.id, b);
            }
            _ => {}
        }
    }
    c
}

impl Client {
    fn dump(&self) -> String {
        let mut out = format!("next {}\n", self.next);
        let mut hol: Vec<String> = self.holidays.iter().map(|(k, v)| format!("holiday {} {v}\n", holiday_text(*k))).collect();
        hol.sort();
        out.extend(hol);
        for (name, r) in &self.res {
            out.push_str(&format!("resource {name} {} {}", r.open, r.close));
            for w in &r.rest {
                out.push_str(&format!(" {w}"));
            }
            out.push('\n');
            let mut bl = r.blackouts.clone();
            bl.sort_unstable();
            for (a, b) in bl {
                out.push_str(&format!("blackout {name} {a} {b}\n"));
            }
            let mut fl = r.flaky.clone();
            fl.sort_unstable();
            for x in fl {
                out.push_str(&format!("flaky {name} {x}\n"));
            }
            if r.tries != 0 {
                out.push_str(&format!("tries {name} {}\n", r.tries));
            }
            for b in self.of(name) {
                out.push_str(&format!("booking {} {name} {} {} {}\n", b.id, b.start, b.stop, b.who));
            }
        }
        out
    }

    fn run<T>(&mut self, f: impl FnOnce(&mut Self) -> Result<T, Error>) -> Result<T, Error> {
        self.calls += 1;
        let r = f(self);
        if let Some(path) = self.save {
            let _ = std::fs::write(path, format!("{}calls {}\n", self.dump(), self.calls));
        }
        r
    }

    fn of(&self, name: &str) -> Vec<Booking> {
        let mut v: Vec<Booking> = self.bookings.values().filter(|b| b.resource == name).cloned().collect();
        v.sort_by_key(|b| (b.start, b.id));
        v
    }

    fn resource(&mut self, name: &str) -> Result<&mut Resource, Error> {
        self.res.get_mut(name).ok_or_else(|| Error::NotFound(format!("no resource {name}")))
    }

    fn holiday_of(&self, d: Date) -> Option<String> {
        self.holidays.get(&(d.year, d.month, d.day)).or_else(|| self.holidays.get(&(0, d.month, d.day))).cloned()
    }

    fn closed(&self, name: &str, d: Date) -> bool {
        let r = &self.res[name];
        (d.month <= 13 && r.rest.contains(&weekday_of(d))) || self.holiday_of(d).is_some()
    }

    /// The blocked and conflict checks of a booking, ignoring booking skip.
    fn screen(&self, name: &str, start: i64, stop: i64, skip: i64) -> Result<(), Error> {
        let r = &self.res[name];
        let day = start / DAY;
        if (stop - 1) / DAY != day || start - day * DAY < r.open || stop - day * DAY > r.close {
            return Err(Error::Blocked("outside opening hours".into()));
        }
        if self.closed(name, must_date(day)) {
            return Err(Error::Blocked("closed that day".into()));
        }
        if r.blackouts.iter().any(|&(a, b)| a < stop && start < b) {
            return Err(Error::Blocked("blacked out".into()));
        }
        if let Some(b) = self.bookings.values().find(|b| b.id != skip && b.resource == name && b.start < stop && start < b.stop) {
            return Err(Error::Conflict(format!("overlaps booking {}", b.id)));
        }
        Ok(())
    }

    fn commit(&mut self, name: &str) -> Result<(), Error> {
        let r = self.resource(name)?;
        r.tries += 1;
        if r.flaky.contains(&r.tries) {
            return Err(Error::Refused("the store refused the write".into()));
        }
        Ok(())
    }

    fn windows(&self, name: &str, day: i64) -> Vec<(i64, i64)> {
        let r = &self.res[name];
        let (lo, hi) = (day * DAY + r.open, day * DAY + r.close);
        let mut busy: Vec<(i64, i64)> = self
            .bookings
            .values()
            .filter(|b| b.resource == name)
            .map(|b| (b.start, b.stop))
            .chain(r.blackouts.iter().copied())
            .filter(|&(a, b)| a < hi && lo < b)
            .map(|(a, b)| (a.max(lo), b.min(hi)))
            .collect();
        busy.sort_unstable();
        let mut out = Vec::new();
        let mut at = lo;
        for (a, b) in busy {
            if a > at {
                out.push((at, a));
            }
            at = at.max(b);
        }
        if at < hi {
            out.push((at, hi));
        }
        out
    }

    /// Returns the date, if it exists.
    pub fn @@cr_date(&mut self, «year: i64, month: i64, day: i64») -> Result<Date, Error> {
        self.run(|_| check_date(Date { year, month, day }))
    }

    /// Parses `Y.MM.DD` text.
    pub fn @@cr_parse_date(&mut self, «text: &str») -> Result<Date, Error> {
        self.run(|_| parse_date(text))
    }

    /// The `Y.MM.DD` text of a date.
    pub fn @@cr_format_date(&mut self, «date: Date») -> Result<String, Error> {
        self.run(|_| check_date(date).map(format_date))
    }

    /// The date's day number.
    pub fn @@cr_day_number(&mut self, «date: Date») -> Result<i64, Error> {
        self.run(|_| check_date(date).map(number))
    }

    /// The date with a day number.
    pub fn @@cr_date_of(&mut self, «day: i64») -> Result<Date, Error> {
        self.run(|_| of_number(day))
    }

    /// The weekday, 0 to 8.
    pub fn @@cr_weekday(&mut self, «date: Date») -> Result<i64, Error> {
        self.run(|_| {
            let d = check_date(date)?;
            if d.month == 14 {
                return Err(Error::Outside("fold days are outside the week".into()));
            }
            Ok(weekday_of(d))
        })
    }

    /// The date `days` days later.
    pub fn @@cr_add_days(&mut self, «date: Date, days: i64») -> Result<Date, Error> {
        self.run(|_| {
            let d = check_date(date)?;
            check_range(days, -TOTAL_DAYS, TOTAL_DAYS, "days")?;
            of_number(number(d) + days)
        })
    }

    /// The same day `months` months later.
    pub fn @@cr_add_months(&mut self, «date: Date, months: i64») -> Result<Date, Error> {
        self.run(|_| {
            let d = check_date(date)?;
            if d.month == 14 || !(-13 * MAX_YEAR..=13 * MAX_YEAR).contains(&months) {
                return Err(invalid("cannot add months"));
            }
            let m = (d.year - 1) * 13 + d.month - 1 + months;
            if !(0..13 * MAX_YEAR).contains(&m) {
                return Err(invalid("result is outside the calendar"));
            }
            Ok(Date { year: m / 13 + 1, month: m % 13 + 1, day: d.day })
        })
    }

    /// The day number of `last` minus that of `first`.
    pub fn @@cr_days_between(&mut self, «first: Date, last: Date») -> Result<i64, Error> {
        self.run(|_| {
            let a = check_date(first)?;
            Ok(number(check_date(last)?) - number(a))
        })
    }

    /// The number of days in a month; month 14 is the fold.
    pub fn @@cr_month_length(&mut self, «year: i64, month: i64») -> Result<i64, Error> {
        self.run(|_| {
            check_range(year, 1, MAX_YEAR, "year")?;
            check_range(month, 1, 14, "month")?;
            Ok(month_len(year, month))
        })
    }

    /// The number of days in a year.
    pub fn @@cr_year_length(&mut self, «year: i64») -> Result<i64, Error> {
        self.run(|_| {
            check_range(year, 1, MAX_YEAR, "year")?;
            Ok(if is_long(year) { 366 } else { 365 })
        })
    }

    /// The first date on or after `date` with the weekday.
    pub fn @@cr_next_weekday(&mut self, «date: Date, weekday: i64») -> Result<Date, Error> {
        self.run(|_| {
            let d = check_date(date)?;
            check_range(weekday, 0, 8, "weekday")?;
            of_number(first_on("weekday", weekday, number(d)))
        })
    }

    /// Parses `HH:MM` text into a minute; `20:00` is 1000.
    pub fn @@cr_parse_time(&mut self, «text: &str») -> Result<i64, Error> {
        self.run(|_| parse_time(text, true))
    }

    /// The `HH:MM` text of a minute from 0 to 1000.
    pub fn @@cr_format_time(&mut self, «minute: i64») -> Result<String, Error> {
        self.run(|_| {
            check_range(minute, 0, DAY, "minute")?;
            Ok(format_time(minute))
        })
    }

    /// The stamp of a minute on a date.
    pub fn @@cr_stamp(&mut self, «date: Date, minute: i64») -> Result<i64, Error> {
        self.run(|_| {
            let d = check_date(date)?;
            check_range(minute, 0, DAY - 1, "minute")?;
            Ok(number(d) * DAY + minute)
        })
    }

    /// The date a stamp falls on.
    pub fn @@cr_stamp_date(&mut self, «stamp: i64») -> Result<Date, Error> {
        self.run(|_| {
            check_stamp(stamp)?;
            of_number(stamp / DAY)
        })
    }

    /// The `Y.MM.DD@HH:MM` text of a stamp.
    pub fn @@cr_format_stamp(&mut self, «stamp: i64») -> Result<String, Error> {
        self.run(|_| {
            check_stamp(stamp)?;
            Ok(format!("{}@{}", format_date(must_date(stamp / DAY)), format_time(stamp % DAY)))
        })
    }

    /// Parses `Y.MM.DD@HH:MM` text into a stamp.
    pub fn @@cr_parse_stamp(&mut self, «text: &str») -> Result<i64, Error> {
        self.run(|_| {
            let parts: Vec<&str> = text.split('@').collect();
            if parts.len() != 2 {
                return Err(invalid(format!("bad stamp {text:?}")));
            }
            let d = parse_date(parts[0])?;
            Ok(number(d) * DAY + parse_time(parts[1], false)?)
        })
    }

    /// The name of the holiday on a date.
    pub fn @@cr_holiday(&mut self, «date: Date») -> Result<String, Error> {
        self.run(|c| {
            let d = check_date(date)?;
            c.holiday_of(d).ok_or_else(|| Error::NotFound("no holiday that day".into()))
        })
    }

    /// Every holiday in a year, in date order.
    pub fn @@cr_holidays(&mut self, «year: i64») -> Result<Vec<(Date, String)>, Error> {
        self.run(|c| {
            check_range(year, 1, MAX_YEAR, "year")?;
            let mut out = Vec::new();
            for month in 1..=14 {
                for day in 1..=month_len(year, month) {
                    let d = Date { year, month, day };
                    if let Some(name) = c.holiday_of(d) {
                        out.push((d, name));
                    }
                }
            }
            Ok(out)
        })
    }

    /// Makes a date a holiday.
    pub fn @@cr_add_holiday(&mut self, «date: Date, name: &str») -> Result<(), Error> {
        self.run(|c| {
            let d = check_date(date)?;
            check_name(name)?;
            if c.holiday_of(d).is_some() {
                return Err(Error::Conflict("already a holiday".into()));
            }
            c.holidays.insert((d.year, d.month, d.day), name.to_string());
            Ok(())
        })
    }

    /// Adds a resource with no rest days.
    pub fn @@cr_add_resource(&mut self, «name: &str, opens: i64, closes: i64») -> Result<(), Error> {
        self.run(|c| {
            check_name(name)?;
            check_range(opens, 0, DAY - 1, "opening")?;
            check_range(closes, opens + 1, DAY, "closing")?;
            if c.res.contains_key(name) {
                return Err(Error::Conflict(format!("resource {name} exists")));
            }
            let r = Resource { open: opens, close: closes, rest: BTreeSet::new(), blackouts: Vec::new(), flaky: Vec::new(), tries: 0 };
            c.res.insert(name.to_string(), r);
            Ok(())
        })
    }

    /// Every resource name, ascending.
    pub fn @@cr_resources(&mut self) -> Result<Vec<String>, Error> {
        self.run(|c| Ok(c.res.keys().cloned().collect()))
    }

    /// A resource's opening and closing minute.
    pub fn @@cr_hours(&mut self, «name: &str») -> Result<(i64, i64), Error> {
        self.run(|c| {
            check_name(name)?;
            let r = c.resource(name)?;
            Ok((r.open, r.close))
        })
    }

    /// Changes a resource's opening hours.
    pub fn @@cr_set_hours(&mut self, «name: &str, opens: i64, closes: i64») -> Result<(), Error> {
        self.run(|c| {
            check_name(name)?;
            check_range(opens, 0, DAY - 1, "opening")?;
            check_range(closes, opens + 1, DAY, "closing")?;
            c.resource(name)?;
            for b in c.bookings.values() {
                let day = b.start / DAY;
                if b.resource == name && (b.start - day * DAY < opens || b.stop - day * DAY > closes) {
                    return Err(Error::Conflict(format!("booking {} falls outside the new hours", b.id)));
                }
            }
            let r = c.resource(name)?;
            r.open = opens;
            r.close = closes;
            Ok(())
        })
    }

    /// A resource's rest weekdays, ascending.
    pub fn @@cr_rest_days(&mut self, «name: &str») -> Result<Vec<i64>, Error> {
        self.run(|c| {
            check_name(name)?;
            Ok(c.resource(name)?.rest.iter().copied().collect())
        })
    }

    /// Makes a weekday a rest day or a working day.
    pub fn @@cr_set_rest(&mut self, «name: &str, weekday: i64, resting: bool») -> Result<(), Error> {
        self.run(|c| {
            check_name(name)?;
            check_range(weekday, 0, 8, "weekday")?;
            let r = c.resource(name)?;
            if resting {
                r.rest.insert(weekday);
            } else {
                r.rest.remove(&weekday);
            }
            Ok(())
        })
    }

    /// Removes a resource that has no bookings.
    pub fn @@cr_remove_resource(&mut self, «name: &str») -> Result<(), Error> {
        self.run(|c| {
            check_name(name)?;
            c.resource(name)?;
            if c.bookings.values().any(|b| b.resource == name) {
                return Err(Error::Conflict(format!("resource {name} has bookings")));
            }
            c.res.remove(name);
            Ok(())
        })
    }

    /// Blacks out a resource from `since` up to `till`.
    pub fn @@cr_add_blackout(&mut self, «resource: &str, since: i64, till: i64») -> Result<(), Error> {
        self.run(|c| {
            check_name(resource)?;
            check_span(since, till)?;
            c.resource(resource)?;
            if c.res[resource].blackouts.iter().any(|&(a, b)| a < till && since < b) {
                return Err(Error::Conflict("overlaps a blackout".into()));
            }
            if c.bookings.values().any(|b| b.resource == resource && b.start < till && since < b.stop) {
                return Err(Error::Conflict("overlaps a booking".into()));
            }
            c.resource(resource)?.blackouts.push((since, till));
            Ok(())
        })
    }

    /// A resource's blackouts, ascending.
    pub fn @@cr_blackouts(&mut self, «resource: &str») -> Result<Vec<(i64, i64)>, Error> {
        self.run(|c| {
            check_name(resource)?;
            let mut v = c.resource(resource)?.blackouts.clone();
            v.sort_unstable();
            Ok(v)
        })
    }

    /// Removes the blackout that starts at `since`.
    pub fn @@cr_lift_blackout(&mut self, «resource: &str, since: i64») -> Result<(), Error> {
        self.run(|c| {
            check_name(resource)?;
            check_stamp(since)?;
            let r = c.resource(resource)?;
            match r.blackouts.iter().position(|s| s.0 == since) {
                Some(i) => {
                    r.blackouts.remove(i);
                    Ok(())
                }
                None => Err(Error::NotFound("no blackout starts there".into())),
            }
        })
    }

    /// Books a resource from `start` up to `stop` and returns the new id.
    pub fn @@cr_book(&mut self, «resource: &str, start: i64, stop: i64, who: &str») -> Result<i64, Error> {
        self.run(|c| {
            check_name(resource)?;
            check_span(start, stop)?;
            check_name(who)?;
            c.resource(resource)?;
            c.screen(resource, start, stop, 0)?;
            c.commit(resource)?;
            let id = c.next;
            c.next += 1;
            c.bookings.insert(id, Booking { id, resource: resource.to_string(), start, stop, who: who.to_string() });
            Ok(id)
        })
    }

    /// Removes a booking.
    pub fn @@cr_cancel(&mut self, «id: i64») -> Result<(), Error> {
        self.run(|c| {
            check_range(id, 1, i64::MAX, "id")?;
            c.bookings.remove(&id).map(|_| ()).ok_or_else(|| Error::NotFound(format!("no booking {id}")))
        })
    }

    /// The booking with an id.
    pub fn @@cr_booking(&mut self, «id: i64») -> Result<Booking, Error> {
        self.run(|c| {
            check_range(id, 1, i64::MAX, "id")?;
            c.bookings.get(&id).cloned().ok_or_else(|| Error::NotFound(format!("no booking {id}")))
        })
    }

    /// Up to `limit` bookings starting from `since` up to `till`, ascending.
    pub fn @@cr_bookings(&mut self, «resource: &str, since: i64, till: i64, limit: i64») -> Result<Vec<Booking>, Error> {
        self.run(|c| {
            check_name(resource)?;
            check_range(since, 0, MAX_STAMP, "since")?;
            check_range(till, since, MAX_STAMP, "till")?;
            check_range(limit, 1, PAGE, "limit")?;
            c.resource(resource)?;
            Ok(c.of(resource).into_iter().filter(|b| b.start >= since && b.start < till).take(limit as usize).collect())
        })
    }

    /// Runs the checks of booking a span without writing anything.
    pub fn @@cr_check(&mut self, «resource: &str, start: i64, stop: i64») -> Result<(), Error> {
        self.run(|c| {
            check_name(resource)?;
            check_span(start, stop)?;
            c.resource(resource)?;
            c.screen(resource, start, stop, 0)
        })
    }

    /// The free windows of a resource on a date.
    pub fn @@cr_free_windows(&mut self, «resource: &str, date: Date») -> Result<Vec<(i64, i64)>, Error> {
        self.run(|c| {
            check_name(resource)?;
            let d = check_date(date)?;
            c.resource(resource)?;
            if c.closed(resource, d) {
                return Err(Error::Blocked("closed that day".into()));
            }
            Ok(c.windows(resource, number(d)))
        })
    }

    /// The earliest stamp from `since` where `length` minutes would fit.
    pub fn @@cr_first_fit(&mut self, «resource: &str, since: i64, length: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_name(resource)?;
            check_stamp(since)?;
            check_range(length, 1, DAY, "length")?;
            c.resource(resource)?;
            let first = since / DAY;
            let mut day = first;
            while day < first + SEARCH_DAYS && day < TOTAL_DAYS {
                if !c.closed(resource, must_date(day)) {
                    for (a, b) in c.windows(resource, day) {
                        let s = a.max(since);
                        if b - s >= length {
                            return Ok(s);
                        }
                    }
                }
                day += 1;
            }
            Err(Error::NotFound("no room within the search horizon".into()))
        })
    }

    /// Moves a booking to a new start, keeping its length.
    pub fn @@cr_move(&mut self, «id: i64, start: i64») -> Result<(), Error> {
        self.run(|c| {
            check_range(id, 1, i64::MAX, "id")?;
            check_stamp(start)?;
            let b = c.bookings.get(&id).cloned().ok_or_else(|| Error::NotFound(format!("no booking {id}")))?;
            let stop = start + b.stop - b.start;
            c.screen(&b.resource, start, stop, id)?;
            c.commit(&b.resource)?;
            if let Some(m) = c.bookings.get_mut(&id) {
                m.start = start;
                m.stop = stop;
            }
            Ok(())
        })
    }

    /// The first `count` dates on or after `first` that a rule picks.
    pub fn @@cr_occurrences(&mut self, «rule: &str, first: Date, count: i64») -> Result<Vec<Date>, Error> {
        self.run(|_| {
            let f: Vec<&str> = rule.split(' ').collect();
            let d = check_date(first)?;
            check_range(count, 1, 100, "count")?;
            let arg = if f.len() == 2 && digits(f[1]) && f[1].len() <= 4 && (f[1] == "0" || !f[1].starts_with('0')) {
                num(f[1])
            } else {
                -1
            };
            let kind = f[0];
            let ok = (f.len() == 1 && kind == "fold")
                || (kind == "every" && (1..=400).contains(&arg))
                || (kind == "weekday" && (0..=8).contains(&arg))
                || (kind == "monthday" && (1..=28).contains(&arg));
            if !ok {
                return Err(invalid(format!("bad rule {rule:?}")));
            }
            let mut out = Vec::new();
            let mut n = first_on(kind, arg, number(d));
            while (out.len() as i64) < count && n < TOTAL_DAYS {
                out.push(must_date(n));
                n = if kind == "every" { n + arg } else { first_on(kind, arg, n + 1) };
            }
            Ok(out)
        })
    }
}

/// Loads the store. Not counted as a call.
pub fn connect() -> Client {
    let text = std::fs::read_to_string(FIXTURE).unwrap_or_default();
    let mut c = parse(&text);
    c.save = Some(STATE);
    c
}
