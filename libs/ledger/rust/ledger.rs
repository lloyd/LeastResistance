//! ledger: double-entry books in integer minor units. See ledger.md.
#![allow(dead_code)]

use std::collections::{BTreeMap, BTreeSet};
use std::fmt;

const FIXTURE: &str = "ledger_fixture.txt";
const STATE: &str = "ledger_state.txt";
const ACCOUNT_MAX: usize = 48;
const AMOUNT_MAX: i64 = 1_000_000_000;
const RATE_MAX: i64 = 1_000_000;
const SCALE_MAX: i64 = 4;
const CURRENCIES_MAX: usize = 16;
const DRAFTS_MAX: usize = 8;
const LINES_MAX: usize = 20;
const PAGE_MAX: i64 = 100;
const TYPES: [&str; 5] = ["asset", "liability", "equity", "income", "expense"];

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Error {
    Invalid(String),
    NotFound(String),
    Conflict(String),
    Unbalanced(String),
    Closed(String),
    Retryable(String),
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Error::Invalid(m) => write!(f, "invalid: {m}"),
            Error::NotFound(m) => write!(f, "not_found: {m}"),
            Error::Conflict(m) => write!(f, "conflict: {m}"),
            Error::Unbalanced(m) => write!(f, "unbalanced: {m}"),
            Error::Closed(m) => write!(f, "closed: {m}"),
            Error::Retryable(m) => write!(f, "retryable: {m}"),
        }
    }
}

impl std::error::Error for Error {}

struct Account {
    kind: String,
    currency: String,
    closed: bool,
}

struct Entry {
    seq: i64,
    date: i64,
    key: String,
    memo: String,
    reverses: i64,
    lines: Vec<(String, i64)>,
}

struct Draft {
    memo: String,
    lines: Vec<(String, i64)>,
}

pub struct Client {
    currencies: BTreeMap<String, i64>,
    rates: BTreeMap<(String, String), (i64, i64)>,
    accounts: BTreeMap<String, Account>,
    periods: BTreeSet<i64>,
    entries: Vec<Entry>,
    drafts: BTreeMap<i64, Draft>,
    faults: BTreeMap<i64, String>,
    attempts: i64,
    next: i64,
    save: Option<&'static str>,
    calls: u64,
}

fn invalid<T>(m: String) -> Result<T, Error> {
    Err(Error::Invalid(m))
}

fn valid_code(s: &str) -> bool {
    s.len() == 3 && s.bytes().all(|b| b.is_ascii_uppercase())
}

fn valid_segment(s: &str) -> bool {
    let b = s.as_bytes();
    (1..=16).contains(&b.len())
        && b[0].is_ascii_lowercase()
        && b.iter().all(|&c| c.is_ascii_lowercase() || c.is_ascii_digit() || c == b'_')
}

fn valid_account(s: &str) -> bool {
    s.len() <= ACCOUNT_MAX && s.split(':').count() <= 4 && s.split(':').all(valid_segment)
}

fn valid_key(s: &str) -> bool {
    let b = s.as_bytes();
    (1..=40).contains(&b.len())
        && (b[0].is_ascii_lowercase() || b[0].is_ascii_digit())
        && b.iter().all(|&c| c.is_ascii_lowercase() || c.is_ascii_digit() || b"_.:-".contains(&c))
}

fn valid_memo(s: &str) -> bool {
    (1..=32).contains(&s.len())
        && s.bytes().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || b"_.:-".contains(&c))
}

fn valid_date(d: i64) -> bool {
    (1900..=2999).contains(&(d / 10000)) && (1..=12).contains(&(d / 100 % 100)) && (1..=31).contains(&(d % 100))
}

fn valid_period(p: i64) -> bool {
    (1900..=2999).contains(&(p / 100)) && (1..=12).contains(&(p % 100))
}

fn check_code(code: &str) -> Result<(), Error> {
    if valid_code(code) { Ok(()) } else { invalid(format!("bad currency code {code:?}")) }
}

fn check_account(name: &str) -> Result<(), Error> {
    if valid_account(name) { Ok(()) } else { invalid(format!("bad account name {name:?}")) }
}

fn check_limit(limit: i64) -> Result<(), Error> {
    if (1..=PAGE_MAX).contains(&limit) { Ok(()) } else { invalid(format!("bad limit {limit}")) }
}

fn check_amount(amount: i64) -> Result<(), Error> {
    if (-AMOUNT_MAX..=AMOUNT_MAX).contains(&amount) { Ok(()) } else { invalid(format!("bad amount {amount}")) }
}

fn check_post_key(key: &str) -> Result<(), Error> {
    if key.is_empty() || valid_key(key) { Ok(()) } else { invalid(format!("bad key {key:?}")) }
}

fn check_date(date: i64) -> Result<(), Error> {
    if valid_date(date) { Ok(()) } else { invalid(format!("bad date {date}")) }
}

fn check_period(period: i64) -> Result<(), Error> {
    if valid_period(period) { Ok(()) } else { invalid(format!("bad period {period}")) }
}

fn parent_of(name: &str) -> &str {
    name.rfind(':').map_or("", |i| &name[..i])
}

fn num(s: Option<&&str>) -> i64 {
    s.and_then(|x| x.parse().ok()).unwrap_or(0)
}

fn text(s: Option<&&str>) -> String {
    s.map_or(String::new(), |x| x.to_string())
}

impl Client {
    fn new(fixture: &str, save: Option<&'static str>) -> Client {
        let mut c = Client {
            currencies: BTreeMap::new(),
            rates: BTreeMap::new(),
            accounts: BTreeMap::new(),
            periods: BTreeSet::new(),
            entries: Vec::new(),
            drafts: BTreeMap::new(),
            faults: BTreeMap::new(),
            attempts: 0,
            next: 1,
            save,
            calls: 0,
        };
        // Lines attach to the entry or draft most recently read.
        let mut target: Option<(bool, i64)> = None;
        for line in fixture.lines() {
            let f: Vec<&str> = line.split_whitespace().collect();
            match f.first().copied() {
                Some("currency") => {
                    c.currencies.insert(text(f.get(1)), num(f.get(2)));
                }
                Some("rate") => {
                    c.rates.insert((text(f.get(1)), text(f.get(2))), (num(f.get(3)), num(f.get(4))));
                }
                Some("account") => {
                    let a = Account { kind: text(f.get(2)), currency: text(f.get(3)), closed: f.get(4) == Some(&"closed") };
                    c.accounts.insert(text(f.get(1)), a);
                }
                Some("period") => {
                    c.periods.insert(num(f.get(1)));
                }
                Some("entry") => {
                    let key = text(f.get(3));
                    c.entries.push(Entry {
                        seq: num(f.get(1)),
                        date: num(f.get(2)),
                        key: if key == "-" { String::new() } else { key },
                        memo: text(f.get(4)),
                        reverses: num(f.get(5)),
                        lines: Vec::new(),
                    });
                    target = Some((true, 0));
                }
                Some("draft") => {
                    let id = num(f.get(1));
                    c.drafts.insert(id, Draft { memo: text(f.get(2)), lines: Vec::new() });
                    target = Some((false, id));
                }
                Some("line") => {
                    let l = (text(f.get(1)), num(f.get(2)));
                    match target {
                        Some((true, _)) => {
                            if let Some(e) = c.entries.last_mut() {
                                e.lines.push(l);
                            }
                        }
                        Some((false, id)) => {
                            if let Some(d) = c.drafts.get_mut(&id) {
                                d.lines.push(l);
                            }
                        }
                        None => {}
                    }
                }
                Some("fault") => {
                    c.faults.insert(num(f.get(1)), text(f.get(2)));
                }
                Some("attempts") => c.attempts = num(f.get(1)),
                _ => {}
            }
        }
        let top = c.drafts.keys().next_back().map_or(0, |k| k + 1);
        c.next = top.max(1);
        c
    }

    fn dump(&self) -> String {
        let mut out = String::new();
        for (code, scale) in &self.currencies {
            out += &format!("currency {code} {scale}\n");
        }
        for ((b, q), (n, d)) in &self.rates {
            out += &format!("rate {b} {q} {n} {d}\n");
        }
        for (name, a) in &self.accounts {
            let state = if a.closed { "closed" } else { "open" };
            out += &format!("account {name} {} {} {state}\n", a.kind, a.currency);
        }
        for p in &self.periods {
            out += &format!("period {p}\n");
        }
        for e in &self.entries {
            let key = if e.key.is_empty() { "-" } else { &e.key };
            out += &format!("entry {} {} {key} {} {}\n", e.seq, e.date, e.memo, e.reverses);
            for (a, v) in &e.lines {
                out += &format!("line {a} {v}\n");
            }
        }
        for (id, d) in &self.drafts {
            out += &format!("draft {id} {}\n", d.memo);
            for (a, v) in &d.lines {
                out += &format!("line {a} {v}\n");
            }
        }
        for (n, kind) in &self.faults {
            out += &format!("fault {n} {kind}\n");
        }
        out += &format!("attempts {}\n", self.attempts);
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

    fn need_currency(&self, code: &str) -> Result<(), Error> {
        if self.currencies.contains_key(code) { Ok(()) } else { Err(Error::NotFound(format!("no currency {code}"))) }
    }

    fn account(&self, name: &str) -> Result<&Account, Error> {
        self.accounts.get(name).ok_or_else(|| Error::NotFound(format!("no account {name}")))
    }

    fn need_draft(&self, draft: i64) -> Result<&Draft, Error> {
        self.drafts.get(&draft).ok_or_else(|| Error::NotFound(format!("no draft {draft}")))
    }

    fn entry(&self, seq: i64) -> Result<&Entry, Error> {
        if seq < 1 || seq > self.entries.len() as i64 {
            return Err(Error::NotFound(format!("no entry {seq}")));
        }
        Ok(&self.entries[(seq - 1) as usize])
    }

    fn by_key(&self, key: &str) -> i64 {
        if key.is_empty() {
            return 0;
        }
        self.entries.iter().find(|e| e.key == key).map_or(0, |e| e.seq)
    }

    fn check_as_of(&self, as_of: i64) -> Result<(), Error> {
        if as_of < 0 || as_of > self.entries.len() as i64 {
            return invalid(format!("bad sequence number {as_of}"));
        }
        Ok(())
    }

    fn sum(&self, as_of: i64, matches: impl Fn(&str) -> bool) -> i64 {
        self.entries[..as_of as usize]
            .iter()
            .flat_map(|e| e.lines.iter())
            .filter(|(a, _)| matches(a))
            .map(|(_, v)| v)
            .sum()
    }

    fn any_closed(&self, lines: &[(String, i64)]) -> Result<(), Error> {
        match lines.iter().find(|(a, _)| self.accounts.get(a).is_some_and(|x| x.closed)) {
            Some((a, _)) => Err(Error::Closed(format!("account {a} is closed"))),
            None => Ok(()),
        }
    }

    /// The step every write shares: count the attempt, apply any scripted
    /// fault, then append the entry. A lost reply still commits, so a retry
    /// with the same key finds the entry.
    fn commit(&mut self, date: i64, key: &str, memo: String, reverses: i64, lines: Vec<(String, i64)>, draft: Option<i64>) -> Result<i64, Error> {
        self.attempts += 1;
        let fault = self.faults.get(&self.attempts).cloned().unwrap_or_default();
        if fault == "fail" {
            return Err(Error::Retryable(format!("attempt {} failed", self.attempts)));
        }
        let seq = self.entries.len() as i64 + 1;
        self.entries.push(Entry { seq, date, key: key.to_string(), memo, reverses, lines });
        if let Some(d) = draft {
            self.drafts.remove(&d);
        }
        if fault == "lost" {
            return Err(Error::Retryable(format!("attempt {} lost its reply", self.attempts)));
        }
        Ok(seq)
    }

    /// Adds a currency.
    pub fn @@lg_add_currency(&mut self, «code: &str, scale: i64») -> Result<(), Error> {
        self.run(|c| {
            check_code(code)?;
            if !(0..=SCALE_MAX).contains(&scale) {
                return invalid(format!("bad scale {scale}"));
            }
            if c.currencies.contains_key(code) {
                return Err(Error::Conflict(format!("currency {code} exists")));
            }
            if c.currencies.len() >= CURRENCIES_MAX {
                return Err(Error::Conflict("too many currencies".to_string()));
            }
            c.currencies.insert(code.to_string(), scale);
            Ok(())
        })
    }

    /// Returns a currency's scale.
    pub fn @@lg_currency_scale(&mut self, «code: &str») -> Result<i64, Error> {
        self.run(|c| {
            check_code(code)?;
            c.need_currency(code)?;
            Ok(c.currencies[code])
        })
    }

    /// Every currency code, ascending.
    pub fn @@lg_currencies(&mut self) -> Result<Vec<String>, Error> {
        self.run(|c| Ok(c.currencies.keys().cloned().collect()))
    }

    /// Removes a currency no account or rate uses.
    pub fn @@lg_drop_currency(&mut self, «code: &str») -> Result<(), Error> {
        self.run(|c| {
            check_code(code)?;
            c.need_currency(code)?;
            if c.accounts.values().any(|a| a.currency == code) {
                return Err(Error::Conflict(format!("currency {code} has accounts")));
            }
            if c.rates.keys().any(|(b, q)| b == code || q == code) {
                return Err(Error::Conflict(format!("currency {code} has rates")));
            }
            c.currencies.remove(code);
            Ok(())
        })
    }

    /// Sets the rate from base to quote.
    pub fn @@lg_set_rate(&mut self, «base: &str, quote: &str, num: i64, den: i64») -> Result<(), Error> {
        self.run(|c| {
            check_code(base)?;
            check_code(quote)?;
            if base == quote {
                return invalid("a rate needs two currencies".to_string());
            }
            for v in [num, den] {
                if !(1..=RATE_MAX).contains(&v) {
                    return invalid(format!("bad rate term {v}"));
                }
            }
            c.need_currency(base)?;
            c.need_currency(quote)?;
            c.rates.insert((base.to_string(), quote.to_string()), (num, den));
            Ok(())
        })
    }

    fn find_rate(&self, base: &str, quote: &str) -> Result<(i64, i64), Error> {
        check_code(base)?;
        check_code(quote)?;
        self.need_currency(base)?;
        self.need_currency(quote)?;
        self.rates
            .get(&(base.to_string(), quote.to_string()))
            .copied()
            .ok_or_else(|| Error::NotFound(format!("no rate {base} {quote}")))
    }

    /// The rate from base to quote as (num, den).
    pub fn @@lg_rate(&mut self, «base: &str, quote: &str») -> Result<(i64, i64), Error> {
        self.run(|c| c.find_rate(base, quote))
    }

    /// Removes the rate from base to quote.
    pub fn @@lg_drop_rate(&mut self, «base: &str, quote: &str») -> Result<(), Error> {
        self.run(|c| {
            c.find_rate(base, quote)?;
            c.rates.remove(&(base.to_string(), quote.to_string()));
            Ok(())
        })
    }

    /// Converts an amount from base to quote, rounding half to even.
    pub fn @@lg_convert(&mut self, «base: &str, quote: &str, amount: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_code(base)?;
            check_code(quote)?;
            check_amount(amount)?;
            c.need_currency(base)?;
            c.need_currency(quote)?;
            if base == quote {
                return Ok(amount);
            }
            let (n, d) = c.find_rate(base, quote)?;
            let p = amount.abs() * n;
            let (mut q, r) = (p / d, p % d);
            if 2 * r > d || (2 * r == d && q % 2 == 1) {
                q += 1;
            }
            Ok(if amount < 0 { -q } else { q })
        })
    }

    /// Opens an account.
    pub fn @@lg_open_account(&mut self, «name: &str, kind: &str, currency: &str») -> Result<(), Error> {
        self.run(|c| {
            check_account(name)?;
            if !TYPES.contains(&kind) {
                return invalid(format!("bad account type {kind:?}"));
            }
            check_code(currency)?;
            c.need_currency(currency)?;
            let parent = parent_of(name);
            if !parent.is_empty() {
                c.account(parent)?;
            }
            if c.accounts.contains_key(name) {
                return Err(Error::Conflict(format!("account {name} exists")));
            }
            if let Some(p) = c.accounts.get(parent) {
                if p.kind != kind || p.currency != currency {
                    return Err(Error::Conflict(format!("account {name} differs from its parent")));
                }
                if p.closed {
                    return Err(Error::Closed(format!("account {parent} is closed")));
                }
            }
            let a = Account { kind: kind.to_string(), currency: currency.to_string(), closed: false };
            c.accounts.insert(name.to_string(), a);
            Ok(())
        })
    }

    /// An account's type.
    pub fn @@lg_account_type(&mut self, «name: &str») -> Result<String, Error> {
        self.run(|c| {
            check_account(name)?;
            Ok(c.account(name)?.kind.clone())
        })
    }

    /// An account's currency code.
    pub fn @@lg_account_currency(&mut self, «name: &str») -> Result<String, Error> {
        self.run(|c| {
            check_account(name)?;
            Ok(c.account(name)?.currency.clone())
        })
    }

    /// Whether an account exists, open or closed.
    pub fn @@lg_account_exists(&mut self, «name: &str») -> Result<bool, Error> {
        self.run(|c| {
            check_account(name)?;
            Ok(c.accounts.contains_key(name))
        })
    }

    /// Whether an account is closed.
    pub fn @@lg_account_closed(&mut self, «name: &str») -> Result<bool, Error> {
        self.run(|c| {
            check_account(name)?;
            Ok(c.account(name)?.closed)
        })
    }

    /// Closes an account with a zero balance and no open account below it.
    pub fn @@lg_close_account(&mut self, «name: &str») -> Result<(), Error> {
        self.run(|c| {
            check_account(name)?;
            if c.account(name)?.closed {
                return Err(Error::Conflict(format!("account {name} is already closed")));
            }
            if c.sum(c.entries.len() as i64, |a| a == name) != 0 {
                return Err(Error::Conflict(format!("account {name} has a balance")));
            }
            let below = format!("{name}:");
            if c.accounts.iter().any(|(k, v)| k.starts_with(&below) && !v.closed) {
                return Err(Error::Conflict(format!("account {name} has open children")));
            }
            if let Some(a) = c.accounts.get_mut(name) {
                a.closed = true;
            }
            Ok(())
        })
    }

    /// Reopens a closed account.
    pub fn @@lg_reopen_account(&mut self, «name: &str») -> Result<(), Error> {
        self.run(|c| {
            check_account(name)?;
            if !c.account(name)?.closed {
                return Err(Error::Conflict(format!("account {name} is open")));
            }
            let parent = parent_of(name);
            if c.accounts.get(parent).is_some_and(|p| p.closed) {
                return Err(Error::Closed(format!("account {parent} is closed")));
            }
            if let Some(a) = c.accounts.get_mut(name) {
                a.closed = false;
            }
            Ok(())
        })
    }

    /// The accounts directly below parent ("" for the top level), ascending, paged.
    pub fn @@lg_children(&mut self, «parent: &str, after: &str, limit: i64») -> Result<Vec<String>, Error> {
        self.run(|c| {
            if !parent.is_empty() {
                check_account(parent)?;
            }
            check_limit(limit)?;
            if !parent.is_empty() {
                c.account(parent)?;
            }
            let prefix = if parent.is_empty() { String::new() } else { format!("{parent}:") };
            let depth = if parent.is_empty() { 0 } else { parent.matches(':').count() + 1 };
            Ok(c.accounts
                .keys()
                .filter(|n| n.starts_with(&prefix) && n.matches(':').count() == depth && n.as_str() > after)
                .take(limit as usize)
                .cloned()
                .collect())
        })
    }

    /// Every account name, ascending, paged.
    pub fn @@lg_accounts(&mut self, «after: &str, limit: i64») -> Result<Vec<String>, Error> {
        self.run(|c| {
            check_limit(limit)?;
            Ok(c.accounts.keys().filter(|n| n.as_str() > after).take(limit as usize).cloned().collect())
        })
    }

    /// Opens an empty draft and returns its number.
    pub fn @@lg_new_draft(&mut self, «memo: &str») -> Result<i64, Error> {
        self.run(|c| {
            if !valid_memo(memo) {
                return invalid(format!("bad memo {memo:?}"));
            }
            if c.drafts.len() >= DRAFTS_MAX {
                return Err(Error::Conflict("too many open drafts".to_string()));
            }
            let id = c.next;
            c.drafts.insert(id, Draft { memo: memo.to_string(), lines: Vec::new() });
            c.next += 1;
            Ok(id)
        })
    }

    /// Adds a line to a draft.
    pub fn @@lg_draft_add(&mut self, «draft: i64, account: &str, amount: i64») -> Result<(), Error> {
        self.run(|c| {
            check_account(account)?;
            check_amount(amount)?;
            if amount == 0 {
                return invalid("a line needs a nonzero amount".to_string());
            }
            c.need_draft(draft)?;
            if c.account(account)?.closed {
                return Err(Error::Closed(format!("account {account} is closed")));
            }
            let d = c.drafts.get_mut(&draft).ok_or_else(|| Error::NotFound(format!("no draft {draft}")))?;
            if d.lines.iter().any(|(a, _)| a == account) {
                return Err(Error::Conflict(format!("account {account} is already on the draft")));
            }
            if d.lines.len() >= LINES_MAX {
                return Err(Error::Conflict("the draft is full".to_string()));
            }
            d.lines.push((account.to_string(), amount));
            Ok(())
        })
    }

    /// Removes an account's line from a draft.
    pub fn @@lg_draft_remove(&mut self, «draft: i64, account: &str») -> Result<(), Error> {
        self.run(|c| {
            check_account(account)?;
            c.need_draft(draft)?;
            let d = c.drafts.get_mut(&draft).ok_or_else(|| Error::NotFound(format!("no draft {draft}")))?;
            match d.lines.iter().position(|(a, _)| a == account) {
                Some(i) => {
                    d.lines.remove(i);
                    Ok(())
                }
                None => Err(Error::NotFound(format!("account {account} is not on the draft"))),
            }
        })
    }

    /// A draft's lines in order.
    pub fn @@lg_draft_lines(&mut self, «draft: i64») -> Result<Vec<(String, i64)>, Error> {
        self.run(|c| Ok(c.need_draft(draft)?.lines.clone()))
    }

    /// The sum of a draft's lines in a currency.
    pub fn @@lg_draft_imbalance(&mut self, «draft: i64, currency: &str») -> Result<i64, Error> {
        self.run(|c| {
            check_code(currency)?;
            let d = c.need_draft(draft)?;
            c.need_currency(currency)?;
            Ok(d.lines.iter().filter(|(a, _)| c.accounts.get(a).is_some_and(|x| x.currency == currency)).map(|(_, v)| v).sum())
        })
    }

    /// Discards a draft.
    pub fn @@lg_draft_discard(&mut self, «draft: i64») -> Result<(), Error> {
        self.run(|c| {
            c.need_draft(draft)?;
            c.drafts.remove(&draft);
            Ok(())
        })
    }

    /// The open draft numbers, ascending.
    pub fn @@lg_drafts(&mut self) -> Result<Vec<i64>, Error> {
        self.run(|c| Ok(c.drafts.keys().copied().collect()))
    }

    /// Posts a draft as the next entry and returns its sequence number.
    pub fn @@lg_post(&mut self, «draft: i64, key: &str, date: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_post_key(key)?;
            check_date(date)?;
            let seen = c.by_key(key);
            if seen != 0 {
                return Ok(seen);
            }
            let d = c.need_draft(draft)?;
            if c.periods.contains(&(date / 100)) {
                return Err(Error::Closed(format!("period {} is closed", date / 100)));
            }
            if d.lines.len() < 2 {
                return invalid("an entry needs two lines".to_string());
            }
            c.any_closed(&d.lines)?;
            let mut totals: BTreeMap<&str, i64> = BTreeMap::new();
            for (a, v) in &d.lines {
                if let Some(x) = c.accounts.get(a) {
                    *totals.entry(x.currency.as_str()).or_default() += v;
                }
            }
            if totals.values().any(|&t| t != 0) {
                return Err(Error::Unbalanced("the lines do not sum to zero in every currency".to_string()));
            }
            let (memo, lines) = (d.memo.clone(), d.lines.clone());
            c.commit(date, key, memo, 0, lines, Some(draft))
        })
    }

    /// Posts the reversal of an entry and returns its sequence number.
    pub fn @@lg_reverse(&mut self, «seq: i64, key: &str, date: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_post_key(key)?;
            check_date(date)?;
            let seen = c.by_key(key);
            if seen != 0 {
                return Ok(seen);
            }
            let e = c.entry(seq)?;
            if date < e.date {
                return invalid("a reversal cannot predate its entry".to_string());
            }
            if c.periods.contains(&(date / 100)) {
                return Err(Error::Closed(format!("period {} is closed", date / 100)));
            }
            if c.entries.iter().any(|x| x.reverses == seq) {
                return Err(Error::Conflict(format!("entry {seq} is already reversed")));
            }
            c.any_closed(&e.lines)?;
            let memo = e.memo.clone();
            let lines = e.lines.iter().map(|(a, v)| (a.clone(), -v)).collect();
            c.commit(date, key, memo, seq, lines, None)
        })
    }

    /// The sequence number of the entry with a key.
    pub fn @@lg_entry_by_key(&mut self, «key: &str») -> Result<i64, Error> {
        self.run(|c| {
            if !valid_key(key) {
                return invalid(format!("bad key {key:?}"));
            }
            match c.by_key(key) {
                0 => Err(Error::NotFound(format!("no entry with key {key}"))),
                seq => Ok(seq),
            }
        })
    }

    /// An entry's date.
    pub fn @@lg_entry_date(&mut self, «seq: i64») -> Result<i64, Error> {
        self.run(|c| Ok(c.entry(seq)?.date))
    }

    /// An entry's memo.
    pub fn @@lg_entry_memo(&mut self, «seq: i64») -> Result<String, Error> {
        self.run(|c| Ok(c.entry(seq)?.memo.clone()))
    }

    /// An entry's key, or "" if it has none.
    pub fn @@lg_entry_key(&mut self, «seq: i64») -> Result<String, Error> {
        self.run(|c| Ok(c.entry(seq)?.key.clone()))
    }

    /// An entry's lines in order.
    pub fn @@lg_entry_lines(&mut self, «seq: i64») -> Result<Vec<(String, i64)>, Error> {
        self.run(|c| Ok(c.entry(seq)?.lines.clone()))
    }

    /// The entry this one reverses, or 0.
    pub fn @@lg_entry_reverses(&mut self, «seq: i64») -> Result<i64, Error> {
        self.run(|c| Ok(c.entry(seq)?.reverses))
    }

    /// The entry that reverses this one, or 0.
    pub fn @@lg_entry_reversed_by(&mut self, «seq: i64») -> Result<i64, Error> {
        self.run(|c| {
            c.entry(seq)?;
            Ok(c.entries.iter().find(|x| x.reverses == seq).map_or(0, |x| x.seq))
        })
    }

    /// The last sequence number, or 0.
    pub fn @@lg_last_seq(&mut self) -> Result<i64, Error> {
        self.run(|c| Ok(c.entries.len() as i64))
    }

    /// Sequence numbers after `after` of entries dated first to last, ascending.
    pub fn @@lg_entries_dated(&mut self, «first: i64, last: i64, after: i64, limit: i64») -> Result<Vec<i64>, Error> {
        self.run(|c| {
            check_date(first)?;
            check_date(last)?;
            if first > last {
                return invalid("first date after last".to_string());
            }
            check_limit(limit)?;
            Ok(c.entries
                .iter()
                .filter(|e| e.seq > after && first <= e.date && e.date <= last)
                .take(limit as usize)
                .map(|e| e.seq)
                .collect())
        })
    }

    /// Keys with a prefix that sort after `after`, ascending, with their sequence numbers.
    pub fn @@lg_keys(&mut self, «prefix: &str, after: &str, limit: i64») -> Result<Vec<(String, i64)>, Error> {
        self.run(|c| {
            check_limit(limit)?;
            let mut hits: Vec<(String, i64)> = c
                .entries
                .iter()
                .filter(|e| !e.key.is_empty() && e.key.starts_with(prefix) && e.key.as_str() > after)
                .map(|e| (e.key.clone(), e.seq))
                .collect();
            hits.sort();
            hits.truncate(limit as usize);
            Ok(hits)
        })
    }

    /// The sum of an account's own lines in entries 1 to as_of.
    pub fn @@lg_balance(&mut self, «account: &str, as_of: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_account(account)?;
            c.check_as_of(as_of)?;
            c.account(account)?;
            Ok(c.sum(as_of, |a| a == account))
        })
    }

    /// The sum over an account and every account below it in entries 1 to as_of.
    pub fn @@lg_rollup(&mut self, «account: &str, as_of: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_account(account)?;
            c.check_as_of(as_of)?;
            c.account(account)?;
            let below = format!("{account}:");
            Ok(c.sum(as_of, |a| a == account || a.starts_with(&below)))
        })
    }

    /// An account's own lines after sequence number `after`, as (seq, amount).
    pub fn @@lg_register(&mut self, «account: &str, after: i64, limit: i64») -> Result<Vec<(i64, i64)>, Error> {
        self.run(|c| {
            check_account(account)?;
            check_limit(limit)?;
            c.account(account)?;
            Ok(c.entries
                .iter()
                .filter(|e| e.seq > after)
                .flat_map(|e| e.lines.iter().filter(|(a, _)| a == account).map(|(_, v)| (e.seq, *v)))
                .take(limit as usize)
                .collect())
        })
    }

    /// Closes a period.
    pub fn @@lg_close_period(&mut self, «period: i64») -> Result<(), Error> {
        self.run(|c| {
            check_period(period)?;
            if !c.periods.insert(period) {
                return Err(Error::Conflict(format!("period {period} is already closed")));
            }
            Ok(())
        })
    }

    /// Reopens a closed period.
    pub fn @@lg_reopen_period(&mut self, «period: i64») -> Result<(), Error> {
        self.run(|c| {
            check_period(period)?;
            if !c.periods.remove(&period) {
                return Err(Error::Conflict(format!("period {period} is open")));
            }
            Ok(())
        })
    }

    /// Whether a period is closed.
    pub fn @@lg_period_closed(&mut self, «period: i64») -> Result<bool, Error> {
        self.run(|c| {
            check_period(period)?;
            Ok(c.periods.contains(&period))
        })
    }

    /// Closed periods after `after`, ascending, paged.
    pub fn @@lg_closed_periods(&mut self, «after: i64, limit: i64») -> Result<Vec<i64>, Error> {
        self.run(|c| {
            check_limit(limit)?;
            Ok(c.periods.iter().copied().filter(|&p| p > after).take(limit as usize).collect())
        })
    }
}

/// Loads the store. Not counted as a call.
pub fn connect() -> Client {
    let text = std::fs::read_to_string(FIXTURE).unwrap_or_default();
    Client::new(&text, Some(STATE))
}
