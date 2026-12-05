//! quant: exact integer quantities, a unit registry, registers and series. See quant.md.
#![allow(dead_code)]

use std::collections::{BTreeMap, BTreeSet};
use std::fmt;

const FIXTURE: &str = "quant_fixture.txt";
const STATE: &str = "quant_state.txt";
const LIMIT: i64 = 1_000_000_000;
const FACTOR_MAX: i64 = 10_000;
const MAX_DIMENSIONS: usize = 64;
const MAX_UNITS: usize = 256;
const MAX_READINGS: usize = 10_000;
const DEFAULT_CAPACITY: i64 = 100;

const BUILTIN_DIMENSIONS: [(&str, &str); 4] = [("length", "m"), ("mass", "g"), ("time", "s"), ("liquid", "ml")];
const BUILTIN_UNITS: [(&str, &str, i64, i64); 17] = [
    ("m", "length", 1, 1),
    ("km", "length", 1000, 1),
    ("cm", "length", 1, 100),
    ("mm", "length", 1, 1000),
    ("in", "length", 127, 5000),
    ("ft", "length", 381, 1250),
    ("yd", "length", 1143, 1250),
    ("g", "mass", 1, 1),
    ("kg", "mass", 1000, 1),
    ("mg", "mass", 1, 1000),
    ("s", "time", 1, 1),
    ("ms", "time", 1, 1000),
    ("min", "time", 60, 1),
    ("h", "time", 3600, 1),
    ("ml", "liquid", 1, 1),
    ("cl", "liquid", 10, 1),
    ("l", "liquid", 1000, 1),
];

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Error {
    Invalid(String),
    NotFound(String),
    Conflict(String),
    Denied(String),
    Busy(String),
    Mismatch(String),
    Inexact(String),
    Insufficient(String),
    Overflow(String),
    Full(String),
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let (kind, m) = match self {
            Error::Invalid(m) => ("invalid", m),
            Error::NotFound(m) => ("not_found", m),
            Error::Conflict(m) => ("conflict", m),
            Error::Denied(m) => ("denied", m),
            Error::Busy(m) => ("busy", m),
            Error::Mismatch(m) => ("mismatch", m),
            Error::Inexact(m) => ("inexact", m),
            Error::Insufficient(m) => ("insufficient", m),
            Error::Overflow(m) => ("overflow", m),
            Error::Full(m) => ("full", m),
        };
        write!(f, "{kind}: {m}")
    }
}

impl std::error::Error for Error {}

/// An integer amount of a unit. Compare quantities of different units with the client.
#[derive(Debug, Clone, PartialEq, Eq, Hash)]
pub struct Quantity {
    pub amount: i64,
    pub unit: String,
}

impl Quantity {
    pub fn new(amount: i64, unit: &str) -> Quantity {
        Quantity { amount, unit: unit.to_string() }
    }
}

#[derive(Clone)]
struct UnitDef {
    dim: String,
    num: i64,
    den: i64,
}

pub struct Client {
    capacity: i64,
    dims: BTreeMap<String, String>,
    units: BTreeMap<String, UnitDef>,
    regs: BTreeMap<String, Quantity>,
    sealed: BTreeSet<String>,
    jams: BTreeMap<String, i64>,
    series: BTreeMap<String, Vec<Quantity>>,
    save: Option<&'static str>,
    calls: u64,
}

fn valid_unit(s: &str) -> bool {
    let b = s.as_bytes();
    (1..=8).contains(&b.len())
        && b[0].is_ascii_alphabetic()
        && b.iter().all(|c| c.is_ascii_alphanumeric() || *c == b'_')
}

fn valid_dim(s: &str) -> bool {
    (1..=12).contains(&s.len()) && s.bytes().all(|c| c.is_ascii_lowercase())
}

fn valid_name(s: &str) -> bool {
    let b = s.as_bytes();
    (1..=16).contains(&b.len())
        && b[0].is_ascii_lowercase()
        && b.iter().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || *c == b'_')
}

fn check(ok: bool, what: &str, s: &str) -> Result<(), Error> {
    if ok { Ok(()) } else { Err(Error::Invalid(format!("bad {what} {s:?}"))) }
}

fn check_qty(q: &Quantity) -> Result<(), Error> {
    check(valid_unit(&q.unit), "unit", &q.unit)?;
    if !(-LIMIT..=LIMIT).contains(&q.amount) {
        return Err(Error::Invalid(format!("bad amount {}", q.amount)));
    }
    Ok(())
}

fn check_mode(mode: &str) -> Result<(), Error> {
    check(matches!(mode, "floor" | "ceil" | "nearest" | "exact"), "mode", mode)
}

fn gcd(mut a: i64, mut b: i64) -> i64 {
    while b != 0 {
        let t = a % b;
        a = b;
        b = t;
    }
    a
}

/// n / d rounded by mode, for d > 0.
fn div_round(n: i64, d: i64, mode: &str) -> Result<i64, Error> {
    let q = n.div_euclid(d);
    let r = n.rem_euclid(d);
    if r == 0 {
        return Ok(q);
    }
    match mode {
        "exact" => Err(Error::Inexact(format!("{n}/{d} is not whole"))),
        "ceil" => Ok(q + 1),
        "nearest" if 2 * r > d || (2 * r == d && q % 2 != 0) => Ok(q + 1),
        _ => Ok(q),
    }
}

fn bounded(v: i64) -> Result<i64, Error> {
    if (-LIMIT..=LIMIT).contains(&v) { Ok(v) } else { Err(Error::Overflow(format!("{v} is out of range"))) }
}

fn parse_text(text: &str) -> Option<(i64, &str)> {
    let (num, unit) = text.split_once(' ')?;
    let digits = num.strip_prefix('-').unwrap_or(num);
    let b = digits.as_bytes();
    if b.is_empty() || b.len() > 10 || !b.iter().all(u8::is_ascii_digit) || (b[0] == b'0' && b.len() > 1) {
        return None;
    }
    if !valid_unit(unit) {
        return None;
    }
    let v: i64 = digits.parse().ok()?;
    Some((if num.starts_with('-') { -v } else { v }, unit))
}

impl Client {
    fn load_text(text: &str, save: Option<&'static str>) -> Client {
        let mut c = Client {
            capacity: DEFAULT_CAPACITY,
            dims: BUILTIN_DIMENSIONS.iter().map(|(d, b)| (d.to_string(), b.to_string())).collect(),
            units: BUILTIN_UNITS
                .iter()
                .map(|(u, d, n, m)| (u.to_string(), UnitDef { dim: d.to_string(), num: *n, den: *m }))
                .collect(),
            regs: BTreeMap::new(),
            sealed: BTreeSet::new(),
            jams: BTreeMap::new(),
            series: BTreeMap::new(),
            save,
            calls: 0,
        };
        let mut cur: Option<String> = None;
        for line in text.lines() {
            let f: Vec<&str> = line.split_whitespace().collect();
            let int = |i: usize| f.get(i).and_then(|s| s.parse::<i64>().ok()).unwrap_or(0);
            match f.as_slice() {
                ["capacity", _, ..] => c.capacity = int(1),
                ["dimension", d, b, ..] => {
                    c.dims.insert(d.to_string(), b.to_string());
                    c.units.insert(b.to_string(), UnitDef { dim: d.to_string(), num: 1, den: 1 });
                }
                ["unit", u, d, _, _, ..] => {
                    c.units.insert(u.to_string(), UnitDef { dim: d.to_string(), num: int(3), den: int(4) });
                }
                ["register", r, _, u, rest @ ..] => {
                    c.regs.insert(r.to_string(), Quantity::new(int(2), u));
                    if rest.first() == Some(&"sealed") {
                        c.sealed.insert(r.to_string());
                    }
                }
                ["jam", r, _, ..] => {
                    c.jams.insert(r.to_string(), int(2));
                }
                ["series", s, ..] => {
                    c.series.entry(s.to_string()).or_default();
                    cur = Some(s.to_string());
                }
                ["reading", _, u, ..] => {
                    if let Some(s) = &cur {
                        c.series.entry(s.clone()).or_default().push(Quantity::new(int(1), u));
                    }
                }
                _ => {}
            }
        }
        c
    }

    fn dump(&self) -> String {
        let mut out = format!("capacity {}\n", self.capacity);
        for (d, b) in &self.dims {
            if !BUILTIN_DIMENSIONS.iter().any(|(x, _)| x == d) {
                out.push_str(&format!("dimension {d} {b}\n"));
            }
        }
        for (u, def) in &self.units {
            let builtin = BUILTIN_UNITS.iter().any(|(x, ..)| x == u);
            let base = self.dims.values().any(|b| b == u);
            if !builtin && !base {
                out.push_str(&format!("unit {u} {} {} {}\n", def.dim, def.num, def.den));
            }
        }
        for (r, q) in &self.regs {
            let tail = if self.sealed.contains(r) { " sealed" } else { "" };
            out.push_str(&format!("register {r} {} {}{tail}\n", q.amount, q.unit));
        }
        for (r, n) in &self.jams {
            if *n > 0 {
                out.push_str(&format!("jam {r} {n}\n"));
            }
        }
        for (s, log) in &self.series {
            out.push_str(&format!("series {s}\n"));
            for q in log {
                out.push_str(&format!("reading {} {}\n", q.amount, q.unit));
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

    fn unit_def(&self, unit: &str) -> Result<UnitDef, Error> {
        self.units.get(unit).cloned().ok_or_else(|| Error::NotFound(format!("no unit {unit}")))
    }

    fn dim_base(&self, dimension: &str) -> Result<String, Error> {
        check(valid_dim(dimension), "dimension", dimension)?;
        self.dims.get(dimension).cloned().ok_or_else(|| Error::NotFound(format!("no dimension {dimension}")))
    }

    fn reg_value(&self, name: &str) -> Result<Quantity, Error> {
        self.regs.get(name).cloned().ok_or_else(|| Error::NotFound(format!("no register {name}")))
    }

    fn guard_write(&mut self, name: &str) -> Result<(), Error> {
        if self.sealed.contains(name) {
            return Err(Error::Denied(format!("register {name} is sealed")));
        }
        if let Some(n) = self.jams.get_mut(name)
            && *n > 0
        {
            *n -= 1;
            return Err(Error::Busy(format!("register {name} is busy")));
        }
        Ok(())
    }

    /// q's amount in unit, rounded by mode; mismatch, inexact, then overflow is the caller's.
    fn amount_in(&self, q: &Quantity, unit: &str, mode: &str) -> Result<i64, Error> {
        let from = self.unit_def(&q.unit)?;
        let to = self.unit_def(unit)?;
        if from.dim != to.dim {
            return Err(Error::Mismatch(format!("{} is {}, {unit} is {}", q.unit, from.dim, to.dim)));
        }
        div_round(q.amount * from.num * to.den, from.den * to.num, mode)
    }

    fn combine(&mut self, a: &Quantity, b: &Quantity, sign: i64) -> Result<Quantity, Error> {
        check_qty(a)?;
        check_qty(b)?;
        self.unit_def(&a.unit)?;
        self.unit_def(&b.unit)?;
        let v = self.amount_in(b, &a.unit, "exact")?;
        Ok(Quantity::new(bounded(a.amount + sign * v)?, &a.unit))
    }

    fn shift(&mut self, name: &str, q: &Quantity, sign: i64) -> Result<Quantity, Error> {
        check(valid_name(name), "register name", name)?;
        check_qty(q)?;
        let cur = self.reg_value(name)?;
        self.unit_def(&q.unit)?;
        self.guard_write(name)?;
        let v = cur.amount + sign * self.amount_in(q, &cur.unit, "exact")?;
        if sign < 0 && v < 0 {
            return Err(Error::Insufficient(format!("register {name} holds {} {}", cur.amount, cur.unit)));
        }
        let next = Quantity::new(bounded(v)?, &cur.unit);
        self.regs.insert(name.to_string(), next.clone());
        Ok(next)
    }

    fn series_of(&self, series: &str) -> Result<&Vec<Quantity>, Error> {
        self.series.get(series).ok_or_else(|| Error::NotFound(format!("no series {series}")))
    }

    /// All dimension names, ascending.
    pub fn @@qu_dimensions(&mut self) -> Result<Vec<String>, Error> {
        self.run(|c| Ok(c.dims.keys().cloned().collect()))
    }

    /// The names of a dimension's units, ascending.
    pub fn @@qu_units(&mut self, «dimension: &str») -> Result<Vec<String>, Error> {
        self.run(|c| {
            c.dim_base(dimension)?;
            Ok(c.units.iter().filter(|(_, d)| d.dim == dimension).map(|(u, _)| u.clone()).collect())
        })
    }

    /// The name of a unit's dimension.
    pub fn @@qu_dimension_of(&mut self, «unit: &str») -> Result<String, Error> {
        self.run(|c| {
            check(valid_unit(unit), "unit", unit)?;
            Ok(c.unit_def(unit)?.dim)
        })
    }

    /// A unit's factor as (num, den) of its dimension's base unit.
    pub fn @@qu_factor(&mut self, «unit: &str») -> Result<(i64, i64), Error> {
        self.run(|c| {
            check(valid_unit(unit), "unit", unit)?;
            let d = c.unit_def(unit)?;
            Ok((d.num, d.den))
        })
    }

    /// The name of a dimension's base unit.
    pub fn @@qu_base_unit(&mut self, «dimension: &str») -> Result<String, Error> {
        self.run(|c| c.dim_base(dimension))
    }

    /// Defines a unit as num/den of an existing unit.
    pub fn @@qu_define_unit(&mut self, «name: &str, base: &str, num: i64, den: i64») -> Result<(), Error> {
        self.run(|c| {
            check(valid_unit(name), "unit", name)?;
            check(valid_unit(base), "unit", base)?;
            for v in [num, den] {
                if !(1..=FACTOR_MAX).contains(&v) {
                    return Err(Error::Invalid(format!("bad factor part {v}")));
                }
            }
            let b = c.unit_def(base)?;
            if c.units.contains_key(name) {
                return Err(Error::Conflict(format!("unit {name} exists")));
            }
            let (n, m) = (b.num * num, b.den * den);
            let g = gcd(n, m);
            let (n, m) = (n / g, m / g);
            if n > FACTOR_MAX || m > FACTOR_MAX {
                return Err(Error::Overflow(format!("factor {n}/{m} is too large")));
            }
            if c.units.len() >= MAX_UNITS {
                return Err(Error::Full("too many units".to_string()));
            }
            c.units.insert(name.to_string(), UnitDef { dim: b.dim, num: n, den: m });
            Ok(())
        })
    }

    /// Creates a dimension with a new base unit.
    pub fn @@qu_define_dimension(&mut self, «dimension: &str, unit: &str») -> Result<(), Error> {
        self.run(|c| {
            check(valid_dim(dimension), "dimension", dimension)?;
            check(valid_unit(unit), "unit", unit)?;
            if c.dims.contains_key(dimension) {
                return Err(Error::Conflict(format!("dimension {dimension} exists")));
            }
            if c.units.contains_key(unit) {
                return Err(Error::Conflict(format!("unit {unit} exists")));
            }
            if c.dims.len() >= MAX_DIMENSIONS || c.units.len() >= MAX_UNITS {
                return Err(Error::Full("too many dimensions or units".to_string()));
            }
            c.dims.insert(dimension.to_string(), unit.to_string());
            c.units.insert(unit.to_string(), UnitDef { dim: dimension.to_string(), num: 1, den: 1 });
            Ok(())
        })
    }

    /// Removes a unit that nothing uses.
    pub fn @@qu_remove_unit(&mut self, «name: &str») -> Result<(), Error> {
        self.run(|c| {
            check(valid_unit(name), "unit", name)?;
            let d = c.unit_def(name)?;
            if BUILTIN_UNITS.iter().any(|(x, ..)| *x == name) || c.dims.get(&d.dim).is_some_and(|b| b == name) {
                return Err(Error::Denied(format!("unit {name} cannot be removed")));
            }
            let used = c.regs.values().any(|q| q.unit == name) || c.series.values().flatten().any(|q| q.unit == name);
            if used {
                return Err(Error::Conflict(format!("unit {name} is in use")));
            }
            c.units.remove(name);
            Ok(())
        })
    }

    /// A checked quantity.
    pub fn @@qu_make(&mut self, «amount: i64, unit: &str») -> Result<Quantity, Error> {
        self.run(|c| {
            let q = Quantity::new(amount, unit);
            check_qty(&q)?;
            c.unit_def(unit)?;
            Ok(q)
        })
    }

    /// Reads "AMOUNT UNIT".
    pub fn @@qu_parse(&mut self, «text: &str») -> Result<Quantity, Error> {
        self.run(|c| {
            let (v, unit) = parse_text(text).ok_or_else(|| Error::Invalid(format!("bad quantity text {text:?}")))?;
            if !(-LIMIT..=LIMIT).contains(&v) {
                return Err(Error::Invalid(format!("amount out of range in {text:?}")));
            }
            c.unit_def(unit)?;
            Ok(Quantity::new(v, unit))
        })
    }

    /// Writes "AMOUNT UNIT".
    pub fn @@qu_format(&mut self, «q: &Quantity») -> Result<String, Error> {
        self.run(|c| {
            check_qty(q)?;
            c.unit_def(&q.unit)?;
            Ok(format!("{} {}", q.amount, q.unit))
        })
    }

    /// q in another unit of its dimension, rounded by mode.
    pub fn @@qu_convert(&mut self, «q: &Quantity, unit: &str, mode: &str») -> Result<Quantity, Error> {
        self.run(|c| {
            check_qty(q)?;
            check(valid_unit(unit), "unit", unit)?;
            check_mode(mode)?;
            c.unit_def(&q.unit)?;
            c.unit_def(unit)?;
            Ok(Quantity::new(bounded(c.amount_in(q, unit, mode)?)?, unit))
        })
    }

    /// a + b in a's unit.
    pub fn @@qu_add(&mut self, «a: &Quantity, b: &Quantity») -> Result<Quantity, Error> {
        self.run(|c| c.combine(a, b, 1))
    }

    /// a - b in a's unit.
    pub fn @@qu_sub(&mut self, «a: &Quantity, b: &Quantity») -> Result<Quantity, Error> {
        self.run(|c| c.combine(a, b, -1))
    }

    /// q * num / den in q's unit, rounded by mode.
    pub fn @@qu_scale(&mut self, «q: &Quantity, num: i64, den: i64, mode: &str») -> Result<Quantity, Error> {
        self.run(|c| {
            check_qty(q)?;
            if !(-FACTOR_MAX..=FACTOR_MAX).contains(&num) {
                return Err(Error::Invalid(format!("bad numerator {num}")));
            }
            if !(1..=FACTOR_MAX).contains(&den) {
                return Err(Error::Invalid(format!("bad denominator {den}")));
            }
            check_mode(mode)?;
            c.unit_def(&q.unit)?;
            Ok(Quantity::new(bounded(div_round(q.amount * num, den, mode)?)?, &q.unit))
        })
    }

    /// -1, 0 or 1 as a is less than, equal to or greater than b.
    pub fn @@qu_compare(&mut self, «a: &Quantity, b: &Quantity») -> Result<i64, Error> {
        self.run(|c| {
            check_qty(a)?;
            check_qty(b)?;
            let da = c.unit_def(&a.unit)?;
            let db = c.unit_def(&b.unit)?;
            if da.dim != db.dim {
                return Err(Error::Mismatch(format!("{} is {}, {} is {}", a.unit, da.dim, b.unit, db.dim)));
            }
            let (x, y) = (a.amount * da.num * db.den, b.amount * db.num * da.den);
            Ok((x > y) as i64 - (x < y) as i64)
        })
    }

    /// Sets a register, creating it if needed.
    pub fn @@qu_store(&mut self, «name: &str, q: &Quantity») -> Result<(), Error> {
        self.run(|c| {
            check(valid_name(name), "register name", name)?;
            check_qty(q)?;
            c.unit_def(&q.unit)?;
            c.guard_write(name)?;
            if !c.regs.contains_key(name) && c.regs.len() as i64 >= c.capacity {
                return Err(Error::Full("no free register".to_string()));
            }
            c.regs.insert(name.to_string(), q.clone());
            Ok(())
        })
    }

    /// A register's quantity.
    pub fn @@qu_load(&mut self, «name: &str») -> Result<Quantity, Error> {
        self.run(|c| {
            check(valid_name(name), "register name", name)?;
            c.reg_value(name)
        })
    }

    /// Removes a register.
    pub fn @@qu_clear(&mut self, «name: &str») -> Result<(), Error> {
        self.run(|c| {
            check(valid_name(name), "register name", name)?;
            c.reg_value(name)?;
            c.guard_write(name)?;
            c.regs.remove(name);
            Ok(())
        })
    }

    /// Whether a register exists.
    pub fn @@qu_exists(&mut self, «name: &str») -> Result<bool, Error> {
        self.run(|c| {
            check(valid_name(name), "register name", name)?;
            Ok(c.regs.contains_key(name))
        })
    }

    /// Up to limit register names with the prefix that sort after `after`, ascending.
    pub fn @@qu_registers(&mut self, «prefix: &str, after: &str, limit: i64») -> Result<Vec<String>, Error> {
        self.run(|c| {
            if !(1..=100).contains(&limit) {
                return Err(Error::Invalid(format!("bad limit {limit}")));
            }
            Ok(c.regs
                .keys()
                .filter(|r| r.starts_with(prefix) && r.as_str() > after)
                .take(limit as usize)
                .cloned()
                .collect())
        })
    }

    /// Adds q to a register in the register's unit.
    pub fn @@qu_deposit(&mut self, «name: &str, q: &Quantity») -> Result<Quantity, Error> {
        self.run(|c| c.shift(name, q, 1))
    }

    /// Subtracts q from a register in the register's unit.
    pub fn @@qu_withdraw(&mut self, «name: &str, q: &Quantity») -> Result<Quantity, Error> {
        self.run(|c| c.shift(name, q, -1))
    }

    /// Converts a register's quantity to another unit.
    pub fn @@qu_rebase(&mut self, «name: &str, unit: &str, mode: &str») -> Result<Quantity, Error> {
        self.run(|c| {
            check(valid_name(name), "register name", name)?;
            check(valid_unit(unit), "unit", unit)?;
            check_mode(mode)?;
            let cur = c.reg_value(name)?;
            c.unit_def(unit)?;
            c.guard_write(name)?;
            let q = Quantity::new(bounded(c.amount_in(&cur, unit, mode)?)?, unit);
            c.regs.insert(name.to_string(), q.clone());
            Ok(q)
        })
    }

    /// Seals a register against writes.
    pub fn @@qu_seal(&mut self, «name: &str») -> Result<(), Error> {
        self.run(|c| {
            check(valid_name(name), "register name", name)?;
            c.reg_value(name)?;
            if !c.sealed.insert(name.to_string()) {
                return Err(Error::Conflict(format!("register {name} is sealed")));
            }
            Ok(())
        })
    }

    /// Unseals a register.
    pub fn @@qu_unseal(&mut self, «name: &str») -> Result<(), Error> {
        self.run(|c| {
            check(valid_name(name), "register name", name)?;
            c.reg_value(name)?;
            if !c.sealed.remove(name) {
                return Err(Error::Conflict(format!("register {name} is not sealed")));
            }
            Ok(())
        })
    }

    /// Appends a reading and returns its index.
    pub fn @@qu_record(&mut self, «series: &str, q: &Quantity») -> Result<i64, Error> {
        self.run(|c| {
            check(valid_name(series), "series name", series)?;
            check_qty(q)?;
            let d = c.unit_def(&q.unit)?;
            if let Some(first) = c.series.get(series).and_then(|l| l.first())
                && c.units[&first.unit].dim != d.dim
            {
                return Err(Error::Mismatch(format!("series {series} is not {}", d.dim)));
            }
            let log = c.series.entry(series.to_string()).or_default();
            if log.len() >= MAX_READINGS {
                return Err(Error::Full(format!("series {series} is full")));
            }
            log.push(q.clone());
            Ok(log.len() as i64 - 1)
        })
    }

    /// Up to limit readings from index start on.
    pub fn @@qu_readings(&mut self, «series: &str, start: i64, limit: i64») -> Result<Vec<Quantity>, Error> {
        self.run(|c| {
            check(valid_name(series), "series name", series)?;
            if !(1..=100).contains(&limit) {
                return Err(Error::Invalid(format!("bad limit {limit}")));
            }
            let log = c.series_of(series)?;
            if start < 0 || start > log.len() as i64 {
                return Err(Error::Invalid(format!("bad start {start}")));
            }
            Ok(log.iter().skip(start as usize).take(limit as usize).cloned().collect())
        })
    }

    /// The number of readings in a series.
    pub fn @@qu_series_length(&mut self, «series: &str») -> Result<i64, Error> {
        self.run(|c| {
            check(valid_name(series), "series name", series)?;
            Ok(c.series_of(series)?.len() as i64)
        })
    }

    /// Keeps a series' first length readings.
    pub fn @@qu_truncate(&mut self, «series: &str, length: i64») -> Result<(), Error> {
        self.run(|c| {
            check(valid_name(series), "series name", series)?;
            let n = c.series_of(series)?.len() as i64;
            if length < 0 || length > n {
                return Err(Error::Invalid(format!("bad length {length}")));
            }
            if let Some(log) = c.series.get_mut(series) {
                log.truncate(length as usize);
            }
            Ok(())
        })
    }
}

/// Loads the store. Not counted as a call.
pub fn connect() -> Client {
    let text = std::fs::read_to_string(FIXTURE).unwrap_or_default();
    Client::load_text(&text, Some(STATE))
}
