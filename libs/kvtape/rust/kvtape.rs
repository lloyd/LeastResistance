//! kvtape: named append-only key-value tapes. See kvtape.md.
#![allow(dead_code)]

use std::collections::{BTreeMap, HashMap};
use std::fmt;

const FIXTURE: &str = "kvtape_fixture.txt";
const STATE: &str = "kvtape_state.txt";
const LIMIT: i64 = 1 << 53;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Error {
    Invalid(String),
    NotFound(String),
    Conflict(String),
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Error::Invalid(m) => write!(f, "invalid: {m}"),
            Error::NotFound(m) => write!(f, "not_found: {m}"),
            Error::Conflict(m) => write!(f, "conflict: {m}"),
        }
    }
}

impl std::error::Error for Error {}

#[derive(Clone)]
struct Record {
    key: String,
    value: Option<i64>,
}

pub struct Client {
    tapes: BTreeMap<String, Vec<Record>>,
    save: Option<&'static str>,
    calls: u64,
}

fn valid_name(s: &str) -> bool {
    (1..=16).contains(&s.len()) && s.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_')
}

fn valid_key(s: &str) -> bool {
    (1..=32).contains(&s.len())
        && s.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b"_.:-".contains(&b))
}

fn check_key(key: &str) -> Result<(), Error> {
    if valid_key(key) { Ok(()) } else { Err(Error::Invalid(format!("bad key {key:?}"))) }
}

fn parse(text: &str) -> BTreeMap<String, Vec<Record>> {
    let mut tapes: BTreeMap<String, Vec<Record>> = BTreeMap::new();
    let mut cur = String::new();
    for line in text.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        match f.as_slice() {
            ["tape", name, ..] => {
                cur = name.to_string();
                tapes.entry(cur.clone()).or_default();
            }
            ["put", k, v, ..] => tapes
                .entry(cur.clone())
                .or_default()
                .push(Record { key: k.to_string(), value: v.parse().ok() }),
            ["del", k, ..] => tapes.entry(cur.clone()).or_default().push(Record { key: k.to_string(), value: None }),
            _ => {}
        }
    }
    tapes
}

fn live(log: &[Record]) -> HashMap<&str, i64> {
    let mut m = HashMap::new();
    for r in log {
        match r.value {
            Some(v) => {
                m.insert(r.key.as_str(), v);
            }
            None => {
                m.remove(r.key.as_str());
            }
        }
    }
    m
}

impl Client {
    fn dump(&self) -> String {
        let mut out = String::new();
        for (name, log) in &self.tapes {
            out.push_str(&format!("tape {name}\n"));
            for r in log {
                match r.value {
                    Some(v) => out.push_str(&format!("put {} {v}\n", r.key)),
                    None => out.push_str(&format!("del {}\n", r.key)),
                }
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

    fn tape(&mut self, tape: &str) -> Result<&mut Vec<Record>, Error> {
        if !valid_name(tape) {
            return Err(Error::Invalid(format!("bad tape name {tape:?}")));
        }
        self.tapes.get_mut(tape).ok_or_else(|| Error::NotFound(format!("no tape {tape}")))
    }

    /// Creates an empty tape.
    pub fn @@create(&mut self, «tape: &str») -> Result<(), Error> {
        self.run(|c| {
            if !valid_name(tape) {
                return Err(Error::Invalid(format!("bad tape name {tape:?}")));
            }
            if c.tapes.contains_key(tape) {
                return Err(Error::Conflict(format!("tape {tape} exists")));
            }
            c.tapes.insert(tape.to_string(), Vec::new());
            Ok(())
        })
    }

    /// Checks that a tape exists.
    pub fn @@open(&mut self, «tape: &str») -> Result<(), Error> {
        self.run(|c| c.tape(tape).map(|_| ()))
    }

    /// Appends a put record and returns its offset.
    pub fn @@put(&mut self, «tape: &str, key: &str, value: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_key(key)?;
            let log = c.tape(tape)?;
            if value <= -LIMIT || value >= LIMIT {
                return Err(Error::Invalid(format!("bad value {value}")));
            }
            log.push(Record { key: key.to_string(), value: Some(value) });
            Ok(log.len() as i64 - 1)
        })
    }

    /// Returns the value of a live key.
    pub fn @@get(&mut self, «tape: &str, key: &str») -> Result<i64, Error> {
        self.run(|c| {
            check_key(key)?;
            let log = c.tape(tape)?;
            live(log).get(key).copied().ok_or_else(|| Error::NotFound(format!("no key {key}")))
        })
    }

    /// Appends a delete record for a live key and returns its offset.
    pub fn @@remove(&mut self, «tape: &str, key: &str») -> Result<i64, Error> {
        self.run(|c| {
            check_key(key)?;
            let log = c.tape(tape)?;
            if !live(log).contains_key(key) {
                return Err(Error::NotFound(format!("no key {key}")));
            }
            log.push(Record { key: key.to_string(), value: None });
            Ok(log.len() as i64 - 1)
        })
    }

    /// Whether a key is live.
    pub fn @@contains(&mut self, «tape: &str, key: &str») -> Result<bool, Error> {
        self.run(|c| {
            check_key(key)?;
            let log = c.tape(tape)?;
            Ok(live(log).contains_key(key))
        })
    }

    /// The number of live keys.
    pub fn @@size(&mut self, «tape: &str») -> Result<i64, Error> {
        self.run(|c| c.tape(tape).map(|log| live(log).len() as i64))
    }

    /// The number of records in the log.
    pub fn @@records(&mut self, «tape: &str») -> Result<i64, Error> {
        self.run(|c| c.tape(tape).map(|log| log.len() as i64))
    }

    /// Up to limit live keys with the prefix that sort after `after`, ascending.
    pub fn @@scan(&mut self, «tape: &str, prefix: &str, after: &str, limit: i64») -> Result<Vec<(String, i64)>, Error> {
        self.run(|c| {
            let log = c.tape(tape)?;
            if !(1..=100).contains(&limit) {
                return Err(Error::Invalid(format!("bad limit {limit}")));
            }
            let m = live(log);
            let mut keys: Vec<&str> = m.keys().copied().filter(|k| k.starts_with(prefix) && *k > after).collect();
            keys.sort_unstable();
            Ok(keys.into_iter().take(limit as usize).map(|k| (k.to_string(), m[k])).collect())
        })
    }

    /// Rewrites the log as one put per live key; returns how many records were dropped.
    pub fn @@compact(&mut self, «tape: &str») -> Result<i64, Error> {
        self.run(|c| {
            let log = c.tape(tape)?;
            let m: HashMap<String, i64> = live(log).into_iter().map(|(k, v)| (k.to_string(), v)).collect();
            let mut last: HashMap<&str, usize> = HashMap::new();
            for (i, r) in log.iter().enumerate() {
                if r.value.is_some() {
                    last.insert(r.key.as_str(), i);
                }
            }
            let mut keep: Vec<(usize, String)> = m.keys().map(|k| (last[k.as_str()], k.clone())).collect();
            keep.sort_unstable();
            let dropped = log.len() - keep.len();
            *log = keep.into_iter().map(|(_, k)| Record { value: Some(m[&k]), key: k }).collect();
            Ok(dropped as i64)
        })
    }

    /// The current number of records, an offset for rewinding.
    pub fn @@mark(&mut self, «tape: &str») -> Result<i64, Error> {
        self.run(|c| c.tape(tape).map(|log| log.len() as i64))
    }

    /// Truncates the log to its first offset records.
    pub fn @@rewind(&mut self, «tape: &str, offset: i64») -> Result<(), Error> {
        self.run(|c| {
            let log = c.tape(tape)?;
            if offset < 0 || offset > log.len() as i64 {
                return Err(Error::Invalid(format!("bad offset {offset}")));
            }
            log.truncate(offset as usize);
            Ok(())
        })
    }
}

/// Loads the store. Not counted as a call.
pub fn connect() -> Client {
    let text = std::fs::read_to_string(FIXTURE).unwrap_or_default();
    Client { tapes: parse(&text), save: Some(STATE), calls: 0 }
}
