//! parcelpost: a shipping service with a tracking state machine. See parcelpost.md.
#![allow(dead_code)]

use std::collections::{BTreeMap, BTreeSet};
use std::fmt;

const FIXTURE: &str = "parcelpost_fixture.txt";
const STATE: &str = "parcelpost_state.txt";
const MAX_AMOUNT: i64 = 1_000_000_000;
const NO_LIMIT: i64 = i64::MAX;
const STATUSES: [&str; 8] = ["created", "labeled", "in_transit", "out_for_delivery", "delivered", "held", "lost", "cancelled"];
const SCANS: [(&str, &str, &str); 7] = [
    ("accept", "labeled", "in_transit"),
    ("arrive", "in_transit", "in_transit"),
    ("depart", "in_transit", "in_transit"),
    ("out", "in_transit", "out_for_delivery"),
    ("miss", "out_for_delivery", "in_transit"),
    ("deliver", "out_for_delivery", "delivered"),
    ("lose", "in_transit", "lost"),
];

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Error {
    Invalid(String),
    NotFound(String),
    Conflict(String),
    Denied(String),
    BadAddress(String),
    Unavailable(String),
    Expired(String),
    Insufficient(String),
    Retryable(String),
    Illegal(String),
}

impl Error {
    /// The kind in lower_snake case, as parcelpost.md names it.
    pub fn kind(&self) -> &'static str {
        match self {
            Error::Invalid(_) => "invalid",
            Error::NotFound(_) => "not_found",
            Error::Conflict(_) => "conflict",
            Error::Denied(_) => "denied",
            Error::BadAddress(_) => "bad_address",
            Error::Unavailable(_) => "unavailable",
            Error::Expired(_) => "expired",
            Error::Insufficient(_) => "insufficient",
            Error::Retryable(_) => "retryable",
            Error::Illegal(_) => "illegal",
        }
    }

    fn message(&self) -> &str {
        match self {
            Error::Invalid(m)
            | Error::NotFound(m)
            | Error::Conflict(m)
            | Error::Denied(m)
            | Error::BadAddress(m)
            | Error::Unavailable(m)
            | Error::Expired(m)
            | Error::Insufficient(m)
            | Error::Retryable(m)
            | Error::Illegal(m) => m,
        }
    }
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}: {}", self.kind(), self.message())
    }
}

impl std::error::Error for Error {}

struct Account {
    balance: i64,
    status: String,
    ledger: Vec<(i64, String)>,
}

struct Address {
    account: String,
    country: String,
    postal: String,
    city: String,
}

struct Parcel {
    account: String,
    status: String,
    weight: i64,
    size: [i64; 3],
    from: i64,
    to: i64,
    origin: i64,
    prev: String,
    reason: String,
    events: Vec<(String, String)>,
}

struct Label {
    parcel: i64,
    carrier: String,
    service: String,
    price: i64,
    status: String,
}

struct Pickup {
    account: String,
    address: i64,
    day: i64,
    status: String,
    members: Vec<i64>,
}

#[derive(Clone)]
struct Quote {
    parcel: i64,
    carrier: String,
    service: String,
    price: i64,
    made: i64,
    weight: i64,
}

pub struct Client {
    save: Option<&'static str>,
    calls: i64,
    ttl: i64,
    seq: i64,
    qseq: i64,
    countries: BTreeMap<String, (i64, i64)>,
    carriers: BTreeMap<String, bool>,
    rates: BTreeMap<(String, String, i64), (i64, i64)>,
    fails: BTreeSet<(String, String, i64)>,
    tries: BTreeMap<(String, String), i64>,
    accounts: BTreeMap<String, Account>,
    addresses: BTreeMap<i64, Address>,
    parcels: BTreeMap<i64, Parcel>,
    labels: BTreeMap<i64, Label>,
    pickups: BTreeMap<i64, Pickup>,
    quotes: BTreeMap<i64, Quote>,
}

fn invalid(what: &str) -> Error {
    Error::Invalid(format!("bad {what}"))
}

fn is_name(s: &str, max: usize, extra: bool) -> bool {
    (1..=max).contains(&s.len())
        && s.bytes().all(|b| b.is_ascii_lowercase() || (extra && (b.is_ascii_digit() || b == b'_')))
}

fn check_name(s: &str) -> Result<(), Error> {
    if is_name(s, 16, true) { Ok(()) } else { Err(invalid("name")) }
}

fn check_carrier(s: &str) -> Result<(), Error> {
    if is_name(s, 16, false) { Ok(()) } else { Err(invalid("name")) }
}

fn parse_id(s: &str, letter: u8) -> Result<i64, Error> {
    let b = s.as_bytes();
    let ok = (2..=10).contains(&b.len())
        && b[0] == letter
        && b[1] != b'0'
        && b[1..].iter().all(|c| c.is_ascii_digit());
    if ok { Ok(s[1..].parse().unwrap_or(0)) } else { Err(invalid("identifier")) }
}

fn check_int(v: i64, lo: i64, hi: i64) -> Result<(), Error> {
    if (lo..=hi).contains(&v) { Ok(()) } else { Err(invalid("number")) }
}

fn check_status(s: &str) -> Result<(), Error> {
    if s.is_empty() || STATUSES.contains(&s) { Ok(()) } else { Err(invalid("status")) }
}

fn check_size(weight: i64, length: i64, width: i64, height: i64) -> Result<(), Error> {
    check_int(weight, 1, 70000)?;
    for side in [length, width, height] {
        check_int(side, 1, 200)?;
    }
    Ok(())
}

fn not_found(what: &str, n: impl fmt::Display) -> Error {
    Error::NotFound(format!("no {what} {n}"))
}

fn num(s: &str) -> i64 {
    if s == "-" || s.is_empty() { 0 } else { s[1..].parse().unwrap_or(0) }
}

fn int(s: &str) -> i64 {
    s.parse().unwrap_or(0)
}

fn reference(letter: char, n: i64) -> String {
    if n == 0 { "-".to_string() } else { format!("{letter}{n}") }
}

fn billable(p: &Parcel) -> i64 {
    p.weight.max((p.size[0] * p.size[1] * p.size[2] + 4) / 5)
}

fn page<T: Clone>(items: &[T], offset: i64, limit: i64) -> Vec<T> {
    items.iter().skip(offset as usize).take(limit as usize).cloned().collect()
}

fn blank_parcel(account: &str, weight: i64, size: [i64; 3], from: i64, to: i64, origin: i64) -> Parcel {
    Parcel {
        account: account.to_string(),
        status: "created".to_string(),
        weight,
        size,
        from,
        to,
        origin,
        prev: "-".to_string(),
        reason: "-".to_string(),
        events: vec![("create".to_string(), "-".to_string())],
    }
}

impl Client {
    fn new(text: &str, save: Option<&'static str>) -> Client {
        let mut c = Client {
            save,
            calls: 0,
            ttl: 5,
            seq: 0,
            qseq: 0,
            countries: BTreeMap::new(),
            carriers: BTreeMap::new(),
            rates: BTreeMap::new(),
            fails: BTreeSet::new(),
            tries: BTreeMap::new(),
            accounts: BTreeMap::new(),
            addresses: BTreeMap::new(),
            parcels: BTreeMap::new(),
            labels: BTreeMap::new(),
            pickups: BTreeMap::new(),
            quotes: BTreeMap::new(),
        };
        let (mut account, mut parcel, mut pickup) = (String::new(), 0, 0);
        for line in text.lines() {
            let f: Vec<&str> = line.split_whitespace().collect();
            match f.as_slice() {
                ["ttl", n, ..] => c.ttl = int(n),
                ["seq", n, ..] => c.seq = int(n),
                ["country", cc, d, z, ..] => {
                    c.countries.insert(cc.to_string(), (int(d), int(z)));
                }
                ["carrier", name, state, ..] => {
                    c.carriers.insert(name.to_string(), *state == "up");
                }
                ["rate", x, s, z, base, per_kg, ..] => {
                    c.rates.insert((x.to_string(), s.to_string(), int(z)), (int(base), int(per_kg)));
                }
                ["fail", op, a, n, ..] => {
                    c.fails.insert((op.to_string(), a.to_string(), int(n)));
                }
                ["tries", op, a, n, ..] => {
                    c.tries.insert((op.to_string(), a.to_string()), int(n));
                }
                ["account", name, balance, status, ..] => {
                    account = name.to_string();
                    c.accounts.insert(account.clone(), Account { balance: int(balance), status: status.to_string(), ledger: vec![] });
                }
                ["ledger", amount, memo, ..] => {
                    if let Some(a) = c.accounts.get_mut(&account) {
                        a.ledger.push((int(amount), memo.to_string()));
                    }
                }
                ["address", id, a, cc, postal, city, ..] => {
                    let rec = Address { account: a.to_string(), country: cc.to_string(), postal: postal.to_string(), city: city.to_string() };
                    c.addresses.insert(num(id), rec);
                }
                ["parcel", id, a, status, w, l, wd, h, from, to, origin, prev, reason, ..] => {
                    parcel = num(id);
                    let mut p = blank_parcel(a, int(w), [int(l), int(wd), int(h)], num(from), num(to), num(origin));
                    p.status = status.to_string();
                    p.prev = prev.to_string();
                    p.reason = reason.to_string();
                    p.events.clear();
                    c.parcels.insert(parcel, p);
                }
                ["event", code, place, ..] => {
                    if let Some(p) = c.parcels.get_mut(&parcel) {
                        p.events.push((code.to_string(), place.to_string()));
                    }
                }
                ["label", id, p, x, s, price, status, ..] => {
                    let rec = Label { parcel: num(p), carrier: x.to_string(), service: s.to_string(), price: int(price), status: status.to_string() };
                    c.labels.insert(num(id), rec);
                }
                ["pickup", id, a, addr, day, status, ..] => {
                    pickup = num(id);
                    let rec = Pickup { account: a.to_string(), address: num(addr), day: int(day), status: status.to_string(), members: vec![] };
                    c.pickups.insert(pickup, rec);
                }
                ["member", p, ..] => {
                    if let Some(k) = c.pickups.get_mut(&pickup) {
                        k.members.push(num(p));
                    }
                }
                _ => {}
            }
        }
        c
    }

    fn dump(&self) -> String {
        let mut out = format!("ttl {}\nseq {}\n", self.ttl, self.seq);
        for (cc, (d, z)) in &self.countries {
            out += &format!("country {cc} {d} {z}\n");
        }
        for (name, up) in &self.carriers {
            out += &format!("carrier {name} {}\n", if *up { "up" } else { "down" });
        }
        for ((x, s, z), (base, per_kg)) in &self.rates {
            out += &format!("rate {x} {s} {z} {base} {per_kg}\n");
        }
        for (op, a, n) in &self.fails {
            out += &format!("fail {op} {a} {n}\n");
        }
        for ((op, a), n) in &self.tries {
            out += &format!("tries {op} {a} {n}\n");
        }
        for (name, a) in &self.accounts {
            out += &format!("account {name} {} {}\n", a.balance, a.status);
            for (amount, memo) in &a.ledger {
                out += &format!("ledger {amount} {memo}\n");
            }
        }
        for (n, a) in &self.addresses {
            out += &format!("address A{n} {} {} {} {}\n", a.account, a.country, a.postal, a.city);
        }
        for (n, p) in &self.parcels {
            out += &format!(
                "parcel P{n} {} {} {} {} {} {} {} {} {} {} {}\n",
                p.account,
                p.status,
                p.weight,
                p.size[0],
                p.size[1],
                p.size[2],
                reference('A', p.from),
                reference('A', p.to),
                reference('P', p.origin),
                p.prev,
                p.reason
            );
            for (code, place) in &p.events {
                out += &format!("event {code} {place}\n");
            }
        }
        for (n, l) in &self.labels {
            out += &format!("label L{n} P{} {} {} {} {}\n", l.parcel, l.carrier, l.service, l.price, l.status);
        }
        for (n, k) in &self.pickups {
            out += &format!("pickup K{n} {} A{} {} {}\n", k.account, k.address, k.day, k.status);
            for m in &k.members {
                out += &format!("member P{m}\n");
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

    fn account_mut(&mut self, name: &str) -> Result<&mut Account, Error> {
        self.accounts.get_mut(name).ok_or_else(|| not_found("account", name))
    }

    fn open_account_mut(&mut self, name: &str) -> Result<&mut Account, Error> {
        let a = self.account_mut(name)?;
        if a.status == "closed" {
            return Err(Error::Denied(format!("account {name} is closed")));
        }
        Ok(a)
    }

    fn parcel_ref(&self, parcel: &str) -> Result<(&Parcel, i64), Error> {
        let n = parse_id(parcel, b'P')?;
        self.parcels.get(&n).map(|p| (p, n)).ok_or_else(|| not_found("parcel", n))
    }

    fn label_ref(&self, label: &str) -> Result<&Label, Error> {
        let n = parse_id(label, b'L')?;
        self.labels.get(&n).ok_or_else(|| not_found("label", n))
    }

    fn pickup_ref(&self, pickup: &str) -> Result<&Pickup, Error> {
        let n = parse_id(pickup, b'K')?;
        self.pickups.get(&n).ok_or_else(|| not_found("pickup", n))
    }

    fn expired(&self, q: &Quote) -> bool {
        self.calls - q.made > self.ttl || billable(&self.parcels[&q.parcel]) != q.weight
    }

    fn quote_ref(&self, quote: &str) -> Result<Quote, Error> {
        let n = parse_id(quote, b'Q')?;
        let q = self.quotes.get(&n).ok_or_else(|| not_found("quote", n))?;
        if self.expired(q) {
            return Err(Error::Expired(format!("quote {quote} expired")));
        }
        Ok(q.clone())
    }

    fn zone(&self, n: i64) -> i64 {
        self.countries[&self.addresses[&n].country].1
    }

    fn validate(&self, country: &str, postal: &str, city: &str) -> Result<i64, Error> {
        let (digits, zone) =
            *self.countries.get(country).ok_or_else(|| Error::BadAddress(format!("unknown country {country:?}")))?;
        if postal.len() as i64 != digits || !postal.bytes().all(|b| b.is_ascii_digit()) {
            return Err(Error::BadAddress(format!("bad postal code {postal:?}")));
        }
        if !is_name(city, 20, false) {
            return Err(Error::BadAddress(format!("bad city {city:?}")));
        }
        Ok(zone)
    }

    fn attempt(&mut self, op: &str, account: &str) -> Result<(), Error> {
        let n = self.tries.entry((op.to_string(), account.to_string())).or_insert(0);
        *n += 1;
        let n = *n;
        if self.fails.contains(&(op.to_string(), account.to_string(), n)) {
            return Err(Error::Retryable(format!("{op} attempt {n} for {account} failed")));
        }
        Ok(())
    }

    fn open_pickup_of(&self, parcel: i64) -> i64 {
        self.pickups
            .iter()
            .find(|(_, k)| k.status == "open" && k.members.contains(&parcel))
            .map_or(0, |(n, _)| *n)
    }

    fn new_id(&mut self) -> i64 {
        self.seq += 1;
        self.seq
    }

    fn live_label_of(&self, parcel: i64) -> i64 {
        self.labels.iter().find(|(_, l)| l.parcel == parcel && l.status == "active").map_or(0, |(n, _)| *n)
    }

    fn account_parcels(&self, account: &str, status: &str) -> Vec<String> {
        self.parcels
            .iter()
            .filter(|(_, p)| p.account == account && (status.is_empty() || p.status == status))
            .map(|(n, _)| format!("P{n}"))
            .collect()
    }

    // Accounts

    /// Creates an account.
    pub fn @@pp_open_account(&mut self, «account: &str») -> Result<(), Error> {
        self.run(|c| {
            check_name(account)?;
            if c.accounts.contains_key(account) {
                return Err(Error::Conflict(format!("account {account} exists")));
            }
            c.accounts.insert(account.to_string(), Account { balance: 0, status: "open".to_string(), ledger: vec![] });
            Ok(())
        })
    }

    /// Closes an account whose balance is 0.
    pub fn @@pp_close_account(&mut self, «account: &str») -> Result<(), Error> {
        self.run(|c| {
            check_name(account)?;
            let a = c.account_mut(account)?;
            if a.status == "closed" {
                return Err(Error::Conflict(format!("account {account} is closed")));
            }
            if a.balance != 0 {
                return Err(Error::Conflict(format!("account {account} has funds")));
            }
            a.status = "closed".to_string();
            Ok(())
        })
    }

    /// The account's balance.
    pub fn @@pp_balance(&mut self, «account: &str») -> Result<i64, Error> {
        self.run(|c| {
            check_name(account)?;
            Ok(c.account_mut(account)?.balance)
        })
    }

    /// "open" or "closed".
    pub fn @@pp_account_status(&mut self, «account: &str») -> Result<String, Error> {
        self.run(|c| {
            check_name(account)?;
            Ok(c.account_mut(account)?.status.clone())
        })
    }

    /// Adds funds; returns the new balance.
    pub fn @@pp_deposit(&mut self, «account: &str, amount: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_name(account)?;
            check_int(amount, 1, MAX_AMOUNT)?;
            let a = c.open_account_mut(account)?;
            a.balance += amount;
            a.ledger.push((amount, "deposit".to_string()));
            Ok(a.balance)
        })
    }

    /// Takes funds; returns the new balance.
    pub fn @@pp_withdraw(&mut self, «account: &str, amount: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_name(account)?;
            check_int(amount, 1, MAX_AMOUNT)?;
            let a = c.open_account_mut(account)?;
            if a.balance < amount {
                return Err(Error::Insufficient(format!("account {account} has {}", a.balance)));
            }
            a.balance -= amount;
            a.ledger.push((-amount, "withdraw".to_string()));
            Ok(a.balance)
        })
    }

    /// Up to limit account names that sort after `after`, ascending.
    pub fn @@pp_list_accounts(&mut self, «after: &str, limit: i64») -> Result<Vec<String>, Error> {
        self.run(|c| {
            check_int(limit, 1, 50)?;
            Ok(c.accounts.keys().filter(|n| n.as_str() > after).take(limit as usize).cloned().collect())
        })
    }

    /// Up to limit ledger entries from offset, as amount and memo pairs.
    pub fn @@pp_ledger(&mut self, «account: &str, offset: i64, limit: i64») -> Result<Vec<(i64, String)>, Error> {
        self.run(|c| {
            check_name(account)?;
            check_int(offset, 0, NO_LIMIT)?;
            check_int(limit, 1, 50)?;
            Ok(page(&c.account_mut(account)?.ledger, offset, limit))
        })
    }

    /// The number of ledger entries.
    pub fn @@pp_ledger_size(&mut self, «account: &str») -> Result<i64, Error> {
        self.run(|c| {
            check_name(account)?;
            Ok(c.account_mut(account)?.ledger.len() as i64)
        })
    }

    // Addresses

    /// Validates and saves an address; returns its identifier.
    pub fn @@pp_add_address(&mut self, «account: &str, country: &str, postal: &str, city: &str») -> Result<String, Error> {
        self.run(|c| {
            check_name(account)?;
            c.open_account_mut(account)?;
            c.validate(country, postal, city)?;
            let n = c.new_id();
            let rec = Address { account: account.to_string(), country: country.to_string(), postal: postal.to_string(), city: city.to_string() };
            c.addresses.insert(n, rec);
            Ok(format!("A{n}"))
        })
    }

    /// Validates an address; returns its country's zone.
    pub fn @@pp_check_address(&mut self, «country: &str, postal: &str, city: &str») -> Result<i64, Error> {
        self.run(|c| c.validate(country, postal, city))
    }

    /// The zone of the address's country.
    pub fn @@pp_address_zone(&mut self, «address: &str») -> Result<i64, Error> {
        self.run(|c| {
            let n = parse_id(address, b'A')?;
            if !c.addresses.contains_key(&n) {
                return Err(not_found("address", n));
            }
            Ok(c.zone(n))
        })
    }

    /// The account the address belongs to.
    pub fn @@pp_address_owner(&mut self, «address: &str») -> Result<String, Error> {
        self.run(|c| {
            let n = parse_id(address, b'A')?;
            c.addresses.get(&n).map(|a| a.account.clone()).ok_or_else(|| not_found("address", n))
        })
    }

    /// Up to limit of the account's address identifiers from offset.
    pub fn @@pp_list_addresses(&mut self, «account: &str, offset: i64, limit: i64») -> Result<Vec<String>, Error> {
        self.run(|c| {
            check_name(account)?;
            check_int(offset, 0, NO_LIMIT)?;
            check_int(limit, 1, 50)?;
            c.account_mut(account)?;
            let all: Vec<String> =
                c.addresses.iter().filter(|(_, a)| a.account == account).map(|(n, _)| format!("A{n}")).collect();
            Ok(page(&all, offset, limit))
        })
    }

    /// Deletes an unused address.
    pub fn @@pp_remove_address(&mut self, «address: &str») -> Result<(), Error> {
        self.run(|c| {
            let n = parse_id(address, b'A')?;
            if !c.addresses.contains_key(&n) {
                return Err(not_found("address", n));
            }
            if c.parcels.values().any(|p| p.status != "cancelled" && (p.from == n || p.to == n)) {
                return Err(Error::Conflict(format!("address {address} is in use")));
            }
            if c.pickups.values().any(|k| k.status == "open" && k.address == n) {
                return Err(Error::Conflict(format!("address {address} has a pickup")));
            }
            c.addresses.remove(&n);
            Ok(())
        })
    }

    // Parcels

    /// Creates a parcel; returns its identifier.
    pub fn @@pp_create_parcel(&mut self, «account: &str, weight: i64, length: i64, width: i64, height: i64») -> Result<String, Error> {
        self.run(|c| {
            check_name(account)?;
            check_size(weight, length, width, height)?;
            c.open_account_mut(account)?;
            let n = c.new_id();
            c.parcels.insert(n, blank_parcel(account, weight, [length, width, height], 0, 0, 0));
            Ok(format!("P{n}"))
        })
    }

    /// Sets or replaces the parcel's route.
    pub fn @@pp_set_route(&mut self, «parcel: &str, from: &str, to: &str») -> Result<(), Error> {
        self.run(|c| {
            let n = parse_id(parcel, b'P')?;
            let a = parse_id(from, b'A')?;
            let b = parse_id(to, b'A')?;
            let owner = c.parcels.get(&n).ok_or_else(|| not_found("parcel", n))?.account.clone();
            let src = c.addresses.get(&a).ok_or_else(|| not_found("address", a))?.account.clone();
            let dst = c.addresses.get(&b).ok_or_else(|| not_found("address", b))?.account.clone();
            let p = c.parcels.get_mut(&n).ok_or_else(|| not_found("parcel", n))?;
            if p.status != "created" {
                return Err(Error::Conflict(format!("parcel {parcel} is {}", p.status)));
            }
            if src != owner || dst != owner {
                return Err(Error::Denied("address of another account".to_string()));
            }
            if a == b {
                return Err(Error::BadAddress("route starts where it ends".to_string()));
            }
            p.from = a;
            p.to = b;
            Ok(())
        })
    }

    /// The parcel's status.
    pub fn @@pp_parcel_status(&mut self, «parcel: &str») -> Result<String, Error> {
        self.run(|c| Ok(c.parcel_ref(parcel)?.0.status.clone()))
    }

    /// The account the parcel belongs to.
    pub fn @@pp_parcel_owner(&mut self, «parcel: &str») -> Result<String, Error> {
        self.run(|c| Ok(c.parcel_ref(parcel)?.0.account.clone()))
    }

    /// The parcel's route, from and to.
    pub fn @@pp_parcel_route(&mut self, «parcel: &str») -> Result<(String, String), Error> {
        self.run(|c| {
            let (p, _) = c.parcel_ref(parcel)?;
            if p.from == 0 {
                return Err(Error::Conflict(format!("parcel {parcel} has no route")));
            }
            Ok((format!("A{}", p.from), format!("A{}", p.to)))
        })
    }

    /// The parcel's weight.
    pub fn @@pp_parcel_weight(&mut self, «parcel: &str») -> Result<i64, Error> {
        self.run(|c| Ok(c.parcel_ref(parcel)?.0.weight))
    }

    /// The parcel's billable weight.
    pub fn @@pp_billable_weight(&mut self, «parcel: &str») -> Result<i64, Error> {
        self.run(|c| Ok(billable(c.parcel_ref(parcel)?.0)))
    }

    /// Replaces the parcel's weight and sides.
    pub fn @@pp_resize_parcel(&mut self, «parcel: &str, weight: i64, length: i64, width: i64, height: i64») -> Result<(), Error> {
        self.run(|c| {
            let n = parse_id(parcel, b'P')?;
            check_size(weight, length, width, height)?;
            let p = c.parcels.get_mut(&n).ok_or_else(|| not_found("parcel", n))?;
            if p.status != "created" {
                return Err(Error::Conflict(format!("parcel {parcel} is {}", p.status)));
            }
            p.weight = weight;
            p.size = [length, width, height];
            Ok(())
        })
    }

    /// Cancels a parcel that has no label.
    pub fn @@pp_cancel_parcel(&mut self, «parcel: &str») -> Result<(), Error> {
        self.run(|c| {
            let n = c.parcel_ref(parcel)?.1;
            let p = c.parcels.get_mut(&n).ok_or_else(|| not_found("parcel", n))?;
            if p.status != "created" {
                return Err(Error::Conflict(format!("parcel {parcel} is {}", p.status)));
            }
            p.status = "cancelled".to_string();
            p.events.push(("cancel".to_string(), "-".to_string()));
            Ok(())
        })
    }

    /// Up to limit of the account's parcels with the status (empty: any), from offset.
    pub fn @@pp_list_parcels(&mut self, «account: &str, status: &str, offset: i64, limit: i64») -> Result<Vec<String>, Error> {
        self.run(|c| {
            check_name(account)?;
            check_status(status)?;
            check_int(offset, 0, NO_LIMIT)?;
            check_int(limit, 1, 50)?;
            c.account_mut(account)?;
            Ok(page(&c.account_parcels(account, status), offset, limit))
        })
    }

    /// How many of the account's parcels have the status (empty: any).
    pub fn @@pp_count_parcels(&mut self, «account: &str, status: &str») -> Result<i64, Error> {
        self.run(|c| {
            check_name(account)?;
            check_status(status)?;
            c.account_mut(account)?;
            Ok(c.account_parcels(account, status).len() as i64)
        })
    }

    /// The parcel's active label.
    pub fn @@pp_parcel_label(&mut self, «parcel: &str») -> Result<String, Error> {
        self.run(|c| {
            let n = c.parcel_ref(parcel)?.1;
            match c.live_label_of(n) {
                0 => Err(Error::NotFound(format!("parcel {parcel} has no label"))),
                l => Ok(format!("L{l}")),
            }
        })
    }

    /// The open pickup the parcel is on.
    pub fn @@pp_parcel_pickup(&mut self, «parcel: &str») -> Result<String, Error> {
        self.run(|c| {
            let n = c.parcel_ref(parcel)?.1;
            match c.open_pickup_of(n) {
                0 => Err(Error::NotFound(format!("parcel {parcel} is on no pickup"))),
                k => Ok(format!("K{k}")),
            }
        })
    }

    // Carriers and quotes

    /// Every carrier's name, ascending.
    pub fn @@pp_list_carriers(&mut self) -> Result<Vec<String>, Error> {
        self.run(|c| Ok(c.carriers.keys().cloned().collect()))
    }

    /// Whether the carrier is up.
    pub fn @@pp_carrier_up(&mut self, «carrier: &str») -> Result<bool, Error> {
        self.run(|c| {
            check_carrier(carrier)?;
            c.carriers.get(carrier).copied().ok_or_else(|| not_found("carrier", carrier))
        })
    }

    /// The carrier's services, ascending.
    pub fn @@pp_list_services(&mut self, «carrier: &str») -> Result<Vec<String>, Error> {
        self.run(|c| {
            check_carrier(carrier)?;
            if !c.carriers.contains_key(carrier) {
                return Err(not_found("carrier", carrier));
            }
            let set: BTreeSet<String> = c.rates.keys().filter(|k| k.0 == carrier).map(|k| k.1.clone()).collect();
            Ok(set.into_iter().collect())
        })
    }

    /// Makes a quote; returns its identifier.
    pub fn @@pp_get_quote(&mut self, «parcel: &str, carrier: &str, service: &str») -> Result<String, Error> {
        self.run(|c| {
            let n = parse_id(parcel, b'P')?;
            check_carrier(carrier)?;
            check_carrier(service)?;
            let p = c.parcels.get(&n).ok_or_else(|| not_found("parcel", n))?;
            let up = *c.carriers.get(carrier).ok_or_else(|| not_found("carrier", carrier))?;
            if p.status != "created" {
                return Err(Error::Conflict(format!("parcel {parcel} is {}", p.status)));
            }
            if p.from == 0 {
                return Err(Error::Conflict(format!("parcel {parcel} has no route")));
            }
            if !up {
                return Err(Error::Unavailable(format!("carrier {carrier} is down")));
            }
            let zone = 1 + (c.zone(p.from) - c.zone(p.to)).abs();
            let key = (carrier.to_string(), service.to_string(), zone);
            let (base, per_kg) =
                *c.rates.get(&key).ok_or_else(|| Error::NotFound(format!("no {carrier} {service} rate for zone {zone}")))?;
            let weight = billable(p);
            c.qseq += 1;
            let q = Quote {
                parcel: n,
                carrier: carrier.to_string(),
                service: service.to_string(),
                price: base + per_kg * ((weight + 999) / 1000),
                made: c.calls,
                weight,
            };
            c.quotes.insert(c.qseq, q);
            Ok(format!("Q{}", c.qseq))
        })
    }

    /// The quoted price.
    pub fn @@pp_quote_price(&mut self, «quote: &str») -> Result<i64, Error> {
        self.run(|c| Ok(c.quote_ref(quote)?.price))
    }

    /// How many more calls may use the quote after this one.
    pub fn @@pp_quote_left(&mut self, «quote: &str») -> Result<i64, Error> {
        self.run(|c| {
            let q = c.quote_ref(quote)?;
            Ok(c.ttl - (c.calls - q.made))
        })
    }

    /// The quote's parcel.
    pub fn @@pp_quote_parcel(&mut self, «quote: &str») -> Result<String, Error> {
        self.run(|c| Ok(format!("P{}", c.quote_ref(quote)?.parcel)))
    }

    /// The quote's carrier and service.
    pub fn @@pp_quote_service(&mut self, «quote: &str») -> Result<(String, String), Error> {
        self.run(|c| {
            let q = c.quote_ref(quote)?;
            Ok((q.carrier, q.service))
        })
    }

    /// The parcel's unexpired quotes, oldest first.
    pub fn @@pp_list_quotes(&mut self, «parcel: &str») -> Result<Vec<String>, Error> {
        self.run(|c| {
            let n = c.parcel_ref(parcel)?.1;
            Ok(c.quotes.iter().filter(|(_, q)| q.parcel == n && !c.expired(q)).map(|(k, _)| format!("Q{k}")).collect())
        })
    }

    // Labels

    /// Buys a label with the quote; returns its identifier.
    pub fn @@pp_buy_label(&mut self, «quote: &str») -> Result<String, Error> {
        self.run(|c| {
            let q = c.quote_ref(quote)?;
            let p = &c.parcels[&q.parcel];
            if p.status != "created" {
                return Err(Error::Conflict(format!("parcel P{} is {}", q.parcel, p.status)));
            }
            if !c.carriers[&q.carrier] {
                return Err(Error::Unavailable(format!("carrier {} is down", q.carrier)));
            }
            let owner = p.account.clone();
            let balance = c.accounts[&owner].balance;
            if balance < q.price {
                return Err(Error::Insufficient(format!("account {owner} has {balance}")));
            }
            c.attempt("label", &owner)?;
            let n = c.new_id();
            let rec = Label { parcel: q.parcel, carrier: q.carrier.clone(), service: q.service.clone(), price: q.price, status: "active".to_string() };
            c.labels.insert(n, rec);
            let a = c.account_mut(&owner)?;
            a.balance -= q.price;
            a.ledger.push((-q.price, format!("L{n}")));
            if let Some(p) = c.parcels.get_mut(&q.parcel) {
                p.status = "labeled".to_string();
                p.events.push(("label".to_string(), "-".to_string()));
            }
            Ok(format!("L{n}"))
        })
    }

    /// The price paid for the label.
    pub fn @@pp_label_price(&mut self, «label: &str») -> Result<i64, Error> {
        self.run(|c| Ok(c.label_ref(label)?.price))
    }

    /// The label's tracking number.
    pub fn @@pp_label_tracking(&mut self, «label: &str») -> Result<String, Error> {
        self.run(|c| {
            let l = c.label_ref(label)?;
            Ok(format!("{}{:06}", l.carrier.to_uppercase(), parse_id(label, b'L')?))
        })
    }

    /// The label's parcel.
    pub fn @@pp_label_parcel(&mut self, «label: &str») -> Result<String, Error> {
        self.run(|c| Ok(format!("P{}", c.label_ref(label)?.parcel)))
    }

    /// "active" or "void".
    pub fn @@pp_label_status(&mut self, «label: &str») -> Result<String, Error> {
        self.run(|c| Ok(c.label_ref(label)?.status.clone()))
    }

    /// The label's carrier and service.
    pub fn @@pp_label_carrier(&mut self, «label: &str») -> Result<(String, String), Error> {
        self.run(|c| {
            let l = c.label_ref(label)?;
            Ok((l.carrier.clone(), l.service.clone()))
        })
    }

    /// Voids an unused label; returns the amount refunded.
    pub fn @@pp_void_label(&mut self, «label: &str») -> Result<i64, Error> {
        self.run(|c| {
            let l = c.label_ref(label)?;
            let (parcel, price) = (l.parcel, l.price);
            if l.status == "void" {
                return Err(Error::Conflict(format!("label {label} is void")));
            }
            let p = &c.parcels[&parcel];
            if p.status != "labeled" {
                return Err(Error::Conflict(format!("parcel P{parcel} is {}", p.status)));
            }
            let owner = p.account.clone();
            if c.open_pickup_of(parcel) != 0 {
                return Err(Error::Conflict(format!("parcel P{parcel} is on a pickup")));
            }
            c.attempt("void", &owner)?;
            let a = c.account_mut(&owner)?;
            a.balance += price;
            a.ledger.push((price, label.to_string()));
            let n = parse_id(label, b'L')?;
            if let Some(l) = c.labels.get_mut(&n) {
                l.status = "void".to_string();
            }
            if let Some(p) = c.parcels.get_mut(&parcel) {
                p.status = "created".to_string();
                p.events.push(("void".to_string(), "-".to_string()));
            }
            Ok(price)
        })
    }

    /// The parcel whose active label has the tracking number.
    pub fn @@pp_find_tracking(&mut self, «tracking: &str») -> Result<String, Error> {
        self.run(|c| {
            let letters = tracking.bytes().take_while(|b| b.is_ascii_uppercase()).count();
            let digits = &tracking[letters..];
            if !(1..=16).contains(&letters) || !(6..=9).contains(&digits.len()) || !digits.bytes().all(|b| b.is_ascii_digit()) {
                return Err(Error::Invalid(format!("bad tracking number {tracking:?}")));
            }
            let n: i64 = digits.parse().unwrap_or(0);
            let carrier = tracking[..letters].to_lowercase();
            match c.labels.get(&n) {
                Some(l) if l.status == "active" && l.carrier == carrier && format!("{n:06}") == digits => {
                    Ok(format!("P{}", l.parcel))
                }
                _ => Err(Error::NotFound(format!("no label with tracking number {tracking}"))),
            }
        })
    }

    /// Every label of the parcel, oldest first.
    pub fn @@pp_list_labels(&mut self, «parcel: &str») -> Result<Vec<String>, Error> {
        self.run(|c| {
            let n = c.parcel_ref(parcel)?.1;
            Ok(c.labels.iter().filter(|(_, l)| l.parcel == n).map(|(k, _)| format!("L{k}")).collect())
        })
    }

    // Pickups

    /// Creates an open pickup; returns its identifier.
    pub fn @@pp_create_pickup(&mut self, «account: &str, address: &str, day: i64») -> Result<String, Error> {
        self.run(|c| {
            check_name(account)?;
            let n = parse_id(address, b'A')?;
            check_int(day, 1, 366)?;
            let status = c.account_mut(account)?.status.clone();
            let owner = c.addresses.get(&n).ok_or_else(|| not_found("address", n))?.account.clone();
            if status == "closed" {
                return Err(Error::Denied(format!("account {account} is closed")));
            }
            if owner != account {
                return Err(Error::Denied(format!("address {address} belongs to another account")));
            }
            if c.pickups.values().any(|k| k.status == "open" && k.address == n && k.day == day) {
                return Err(Error::Conflict(format!("a pickup at {address} on day {day} exists")));
            }
            let k = c.new_id();
            let rec = Pickup { account: account.to_string(), address: n, day, status: "open".to_string(), members: vec![] };
            c.pickups.insert(k, rec);
            Ok(format!("K{k}"))
        })
    }

    /// Adds the parcel to the pickup.
    pub fn @@pp_pickup_add(&mut self, «pickup: &str, parcel: &str») -> Result<(), Error> {
        self.run(|c| {
            let k = parse_id(pickup, b'K')?;
            let n = parse_id(parcel, b'P')?;
            let pk = c.pickups.get(&k).ok_or_else(|| not_found("pickup", k))?;
            let p = c.parcels.get(&n).ok_or_else(|| not_found("parcel", n))?;
            if pk.status != "open" {
                return Err(Error::Conflict(format!("pickup {pickup} is {}", pk.status)));
            }
            if p.account != pk.account {
                return Err(Error::Denied(format!("parcel {parcel} belongs to another account")));
            }
            if p.status != "labeled" {
                return Err(Error::Conflict(format!("parcel {parcel} is {}", p.status)));
            }
            if c.open_pickup_of(n) != 0 {
                return Err(Error::Conflict(format!("parcel {parcel} is on a pickup")));
            }
            if p.from != pk.address {
                return Err(Error::Conflict(format!("parcel {parcel} does not start at the pickup")));
            }
            if let Some(pk) = c.pickups.get_mut(&k) {
                pk.members.push(n);
            }
            Ok(())
        })
    }

    /// Takes the parcel off the pickup.
    pub fn @@pp_pickup_remove(&mut self, «pickup: &str, parcel: &str») -> Result<(), Error> {
        self.run(|c| {
            let k = parse_id(pickup, b'K')?;
            let n = parse_id(parcel, b'P')?;
            if !c.pickups.contains_key(&k) {
                return Err(not_found("pickup", k));
            }
            if !c.parcels.contains_key(&n) {
                return Err(not_found("parcel", n));
            }
            let pk = c.pickups.get_mut(&k).ok_or_else(|| not_found("pickup", k))?;
            if pk.status != "open" {
                return Err(Error::Conflict(format!("pickup {pickup} is {}", pk.status)));
            }
            match pk.members.iter().position(|m| *m == n) {
                Some(i) => {
                    pk.members.remove(i);
                    Ok(())
                }
                None => Err(Error::Conflict(format!("parcel {parcel} is not on pickup {pickup}"))),
            }
        })
    }

    /// The pickup's parcels in the order they were added.
    pub fn @@pp_pickup_parcels(&mut self, «pickup: &str») -> Result<Vec<String>, Error> {
        self.run(|c| Ok(c.pickup_ref(pickup)?.members.iter().map(|m| format!("P{m}")).collect()))
    }

    /// "open", "done" or "cancelled".
    pub fn @@pp_pickup_status(&mut self, «pickup: &str») -> Result<String, Error> {
        self.run(|c| Ok(c.pickup_ref(pickup)?.status.clone()))
    }

    /// Cancels an open pickup.
    pub fn @@pp_cancel_pickup(&mut self, «pickup: &str») -> Result<(), Error> {
        self.run(|c| {
            c.pickup_ref(pickup)?;
            let k = parse_id(pickup, b'K')?;
            let pk = c.pickups.get_mut(&k).ok_or_else(|| not_found("pickup", k))?;
            if pk.status != "open" {
                return Err(Error::Conflict(format!("pickup {pickup} is {}", pk.status)));
            }
            pk.status = "cancelled".to_string();
            pk.members.clear();
            Ok(())
        })
    }

    /// Collects the pickup; returns how many parcels were accepted.
    pub fn @@pp_complete_pickup(&mut self, «pickup: &str») -> Result<i64, Error> {
        self.run(|c| {
            let pk = c.pickup_ref(pickup)?;
            if pk.status != "open" {
                return Err(Error::Conflict(format!("pickup {pickup} is {}", pk.status)));
            }
            if pk.members.is_empty() {
                return Err(Error::Conflict(format!("pickup {pickup} is empty")));
            }
            let (owner, members) = (pk.account.clone(), pk.members.clone());
            c.attempt("pickup", &owner)?;
            let mut accepted = 0;
            for n in members {
                if let Some(p) = c.parcels.get_mut(&n)
                    && p.status == "labeled"
                {
                    p.status = "in_transit".to_string();
                    p.events.push(("accept".to_string(), "pickup".to_string()));
                    accepted += 1;
                }
            }
            let k = parse_id(pickup, b'K')?;
            if let Some(pk) = c.pickups.get_mut(&k) {
                pk.status = "done".to_string();
            }
            Ok(accepted)
        })
    }

    /// Up to limit of the account's pickups from offset.
    pub fn @@pp_list_pickups(&mut self, «account: &str, offset: i64, limit: i64») -> Result<Vec<String>, Error> {
        self.run(|c| {
            check_name(account)?;
            check_int(offset, 0, NO_LIMIT)?;
            check_int(limit, 1, 50)?;
            c.account_mut(account)?;
            let all: Vec<String> =
                c.pickups.iter().filter(|(_, k)| k.account == account).map(|(n, _)| format!("K{n}")).collect();
            Ok(page(&all, offset, limit))
        })
    }

    // Tracking

    /// Records a scan; returns the parcel's new status.
    pub fn @@pp_scan(&mut self, «parcel: &str, event: &str, place: &str») -> Result<String, Error> {
        self.run(|c| {
            let n = parse_id(parcel, b'P')?;
            if !SCANS.iter().any(|s| s.0 == event) {
                return Err(Error::Invalid(format!("bad event code {event:?}")));
            }
            check_name(place)?;
            let p = c.parcels.get_mut(&n).ok_or_else(|| not_found("parcel", n))?;
            let Some(row) = SCANS.iter().find(|s| s.0 == event && s.1 == p.status) else {
                return Err(Error::Illegal(format!("cannot {event} a parcel that is {}", p.status)));
            };
            p.status = row.2.to_string();
            p.events.push((event.to_string(), place.to_string()));
            Ok(p.status.clone())
        })
    }

    /// Up to limit of the parcel's events numbered after `after`, as code and place pairs.
    pub fn @@pp_history(&mut self, «parcel: &str, after: i64, limit: i64») -> Result<Vec<(String, String)>, Error> {
        self.run(|c| {
            let n = parse_id(parcel, b'P')?;
            check_int(after, 0, NO_LIMIT)?;
            check_int(limit, 1, 20)?;
            let p = c.parcels.get(&n).ok_or_else(|| not_found("parcel", n))?;
            Ok(page(&p.events, after, limit))
        })
    }

    /// The number of events in the parcel's history.
    pub fn @@pp_event_count(&mut self, «parcel: &str») -> Result<i64, Error> {
        self.run(|c| Ok(c.parcel_ref(parcel)?.0.events.len() as i64))
    }

    /// Holds a parcel in transit or out for delivery.
    pub fn @@pp_hold(&mut self, «parcel: &str, reason: &str») -> Result<(), Error> {
        self.run(|c| {
            let n = parse_id(parcel, b'P')?;
            check_name(reason)?;
            let p = c.parcels.get_mut(&n).ok_or_else(|| not_found("parcel", n))?;
            if p.status != "in_transit" && p.status != "out_for_delivery" {
                return Err(Error::Illegal(format!("cannot hold a parcel that is {}", p.status)));
            }
            p.prev = std::mem::replace(&mut p.status, "held".to_string());
            p.reason = reason.to_string();
            p.events.push(("hold".to_string(), reason.to_string()));
            Ok(())
        })
    }

    /// Releases a held parcel; returns its restored status.
    pub fn @@pp_release(&mut self, «parcel: &str») -> Result<String, Error> {
        self.run(|c| {
            let n = c.parcel_ref(parcel)?.1;
            let p = c.parcels.get_mut(&n).ok_or_else(|| not_found("parcel", n))?;
            if p.status != "held" {
                return Err(Error::Illegal(format!("cannot release a parcel that is {}", p.status)));
            }
            p.status = std::mem::replace(&mut p.prev, "-".to_string());
            p.reason = "-".to_string();
            p.events.push(("release".to_string(), "-".to_string()));
            Ok(p.status.clone())
        })
    }

    /// Why a held parcel is held.
    pub fn @@pp_hold_reason(&mut self, «parcel: &str») -> Result<String, Error> {
        self.run(|c| {
            let (p, _) = c.parcel_ref(parcel)?;
            if p.status != "held" {
                return Err(Error::Conflict(format!("parcel {parcel} is not held")));
            }
            Ok(p.reason.clone())
        })
    }

    /// Creates a return for a delivered parcel; returns the new parcel's identifier.
    pub fn @@pp_create_return(&mut self, «parcel: &str») -> Result<String, Error> {
        self.run(|c| {
            let (p, n) = c.parcel_ref(parcel)?;
            if p.status != "delivered" {
                return Err(Error::Conflict(format!("parcel {parcel} is {}", p.status)));
            }
            if c.parcels.values().any(|r| r.origin == n && r.status != "cancelled") {
                return Err(Error::Conflict(format!("parcel {parcel} has a return")));
            }
            let r = blank_parcel(&p.account, p.weight, p.size, p.to, p.from, n);
            let id = c.new_id();
            c.parcels.insert(id, r);
            if let Some(p) = c.parcels.get_mut(&n) {
                p.events.push(("return".to_string(), format!("P{id}")));
            }
            Ok(format!("P{id}"))
        })
    }

    /// The parcel's latest return.
    pub fn @@pp_return_of(&mut self, «parcel: &str») -> Result<String, Error> {
        self.run(|c| {
            let n = c.parcel_ref(parcel)?.1;
            match c.parcels.iter().rev().find(|(_, r)| r.origin == n) {
                Some((r, _)) => Ok(format!("P{r}")),
                None => Err(Error::NotFound(format!("parcel {parcel} has no return"))),
            }
        })
    }
}

/// Loads the store. Not counted as a call.
pub fn connect() -> Client {
    let text = std::fs::read_to_string(FIXTURE).unwrap_or_default();
    Client::new(&text, Some(STATE))
}
