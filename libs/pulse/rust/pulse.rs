//! pulse: event streams on a virtual clock. See pulse.md.
#![allow(dead_code)]

use std::collections::BTreeMap;
use std::fmt;

const FIXTURE: &str = "pulse_fixture.txt";
const STATE: &str = "pulse_state.txt";
const LIM: i64 = 1_000_000_000_000;
const MAX: usize = 100;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Error {
    Invalid(String),
    NotFound(String),
    Conflict(String),
    Retryable(String),
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Error::Invalid(m) => write!(f, "invalid: {m}"),
            Error::NotFound(m) => write!(f, "not_found: {m}"),
            Error::Conflict(m) => write!(f, "conflict: {m}"),
            Error::Retryable(m) => write!(f, "retryable: {m}"),
        }
    }
}

impl std::error::Error for Error {}

/// One emitted value.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Event {
    pub id: i64,
    pub tick: i64,
    pub value: i64,
}

/// Handles one event and returns whether it handled it.
pub type Callback = Box<dyn FnMut(&Event) -> bool>;

struct Stream {
    kind: String,
    parents: Vec<String>,
    a: i64,
    b: i64,
    emitted: i64,
    // Window: c values seen, d their sum. Debounce: c due tick (0 = idle), d held value.
    c: i64,
    d: i64,
}

impl Stream {
    fn new(kind: &str, parents: Vec<String>, a: i64, b: i64) -> Self {
        Stream { kind: kind.to_string(), parents, a, b, emitted: 0, c: 0, d: 0 }
    }
}

struct Entry {
    tick: i64,
    source: String,
    value: i64,
}

#[derive(Default)]
struct Sub {
    stream: String,
    cb: Option<Callback>,
    pending: Vec<Event>,
    dead: Vec<Event>,
    backlog: Vec<Event>,
    stall: i64,
}

pub struct Client {
    clock: i64,
    next_event: i64,
    next_sub: i64,
    streams: BTreeMap<String, Stream>,
    subs: BTreeMap<i64, Sub>,
    jam: BTreeMap<String, i64>,
    schedule: Vec<Entry>,
    save: Option<&'static str>,
    calls: u64,
    emits: i64,
}

fn valid_name(s: &str) -> bool {
    (1..=16).contains(&s.len()) && s.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_')
}

fn check_name(name: &str) -> Result<(), Error> {
    if valid_name(name) { Ok(()) } else { Err(Error::Invalid(format!("bad stream name {name:?}"))) }
}

fn check_value(v: i64) -> Result<(), Error> {
    if (-LIM..=LIM).contains(&v) { Ok(()) } else { Err(Error::Invalid(format!("bad value {v}"))) }
}

fn clamp(v: i64) -> i64 {
    v.clamp(-LIM, LIM)
}

fn insert(list: &mut Vec<Event>, ev: Event) {
    let i = list.partition_point(|e| e.id < ev.id);
    list.insert(i, ev);
}

fn page(list: &[Event], after: i64, limit: i64) -> Result<Vec<Event>, Error> {
    if !(1..=100).contains(&limit) {
        return Err(Error::Invalid(format!("bad limit {limit}")));
    }
    Ok(list.iter().filter(|e| e.id > after).take(limit as usize).copied().collect())
}

fn num(f: &[&str], i: usize) -> i64 {
    f.get(i).and_then(|s| s.parse().ok()).unwrap_or(0)
}

impl Client {
    fn parse(&mut self, text: &str) {
        for line in text.lines() {
            let f: Vec<&str> = line.split_whitespace().collect();
            let Some(&k) = f.first() else { continue };
            match k {
                "clock" => self.clock = num(&f, 1),
                "next_event" => self.next_event = num(&f, 1),
                "next_sub" => self.next_sub = num(&f, 1),
                "stream" => {
                    let kind = f[2];
                    let mut s = match kind {
                        "source" => Stream::new(kind, vec![], 0, 0),
                        "merge" => Stream::new(kind, vec![f[4].to_string(), f[5].to_string()], 0, 0),
                        "map" | "filter" => Stream::new(kind, vec![f[4].to_string()], num(&f, 5), num(&f, 6)),
                        _ => {
                            let mut s = Stream::new(kind, vec![f[4].to_string()], num(&f, 5), 0);
                            s.c = num(&f, 6);
                            s.d = num(&f, 7);
                            s
                        }
                    };
                    s.emitted = num(&f, 3);
                    self.streams.insert(f[1].to_string(), s);
                }
                "at" => self.schedule.push(Entry { tick: num(&f, 1), source: f[2].to_string(), value: num(&f, 3) }),
                "jam" => {
                    self.jam.insert(f[1].to_string(), num(&f, 2));
                }
                "sub" => {
                    self.subs.insert(num(&f, 1), Sub { stream: f[2].to_string(), ..Sub::default() });
                }
                "stall" => {
                    if let Some(s) = self.subs.get_mut(&num(&f, 1)) {
                        s.stall = num(&f, 2);
                    }
                }
                "pending" | "dead" | "backlog" => {
                    if let Some(s) = self.subs.get_mut(&num(&f, 1)) {
                        let ev = Event { id: num(&f, 2), tick: num(&f, 3), value: num(&f, 4) };
                        match k {
                            "pending" => s.pending.push(ev),
                            "dead" => s.dead.push(ev),
                            _ => s.backlog.push(ev),
                        }
                    }
                }
                _ => {}
            }
        }
        self.schedule.sort_by(|x, y| (x.tick, &x.source).cmp(&(y.tick, &y.source)));
        for s in self.subs.values_mut() {
            s.pending.sort_by_key(|e| e.id);
            s.dead.sort_by_key(|e| e.id);
            s.backlog.sort_by_key(|e| e.id);
        }
    }

    fn dump(&self) -> String {
        let mut out = format!("clock {}\nnext_event {}\nnext_sub {}\n", self.clock, self.next_event, self.next_sub);
        for (name, s) in &self.streams {
            out.push_str(&format!("stream {name} {} {}", s.kind, s.emitted));
            match s.kind.as_str() {
                "map" | "filter" => out.push_str(&format!(" {} {} {}", s.parents[0], s.a, s.b)),
                "window" | "debounce" => out.push_str(&format!(" {} {} {} {}", s.parents[0], s.a, s.c, s.d)),
                "merge" => out.push_str(&format!(" {} {}", s.parents[0], s.parents[1])),
                _ => {}
            }
            out.push('\n');
        }
        for (name, n) in &self.jam {
            if *n > 0 {
                out.push_str(&format!("jam {name} {n}\n"));
            }
        }
        for e in &self.schedule {
            out.push_str(&format!("at {} {} {}\n", e.tick, e.source, e.value));
        }
        for (id, s) in &self.subs {
            out.push_str(&format!("sub {id} {}\n", s.stream));
            if s.stall > 0 {
                out.push_str(&format!("stall {id} {}\n", s.stall));
            }
            for (k, list) in [("pending", &s.pending), ("dead", &s.dead), ("backlog", &s.backlog)] {
                for e in list {
                    out.push_str(&format!("{k} {id} {} {} {}\n", e.id, e.tick, e.value));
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

    fn stream(&mut self, name: &str) -> Result<&mut Stream, Error> {
        check_name(name)?;
        self.streams.get_mut(name).ok_or_else(|| Error::NotFound(format!("no stream {name}")))
    }

    fn source(&mut self, name: &str) -> Result<(), Error> {
        if self.stream(name)?.kind != "source" {
            return Err(Error::Invalid(format!("{name} is not a source")));
        }
        Ok(())
    }

    fn sub(&mut self, id: i64) -> Result<&mut Sub, Error> {
        self.subs.get_mut(&id).ok_or_else(|| Error::NotFound(format!("no subscription {id}")))
    }

    fn children(&self, name: &str) -> Vec<String> {
        self.streams.iter().filter(|(_, s)| s.parents.iter().any(|p| p == name)).map(|(n, _)| n.clone()).collect()
    }

    fn emit(&mut self, name: &str, value: i64) {
        let ev = Event { id: self.next_event, tick: self.clock, value };
        self.next_event += 1;
        self.emits += 1;
        if let Some(s) = self.streams.get_mut(name) {
            s.emitted += 1;
        }
        for sub in self.subs.values_mut().filter(|s| s.stream == name) {
            deliver(sub, ev);
        }
        for child in self.children(name) {
            self.feed(&child, value);
        }
    }

    fn feed(&mut self, name: &str, v: i64) {
        let Some(s) = self.streams.get_mut(name) else { return };
        match s.kind.as_str() {
            "map" => {
                let out = clamp(v * s.a + s.b);
                self.emit(name, out);
            }
            "filter" => {
                if v.rem_euclid(s.a) == s.b {
                    self.emit(name, v);
                }
            }
            "window" => {
                s.c += 1;
                s.d += v;
                if s.c == s.a {
                    let total = clamp(s.d);
                    s.c = 0;
                    s.d = 0;
                    self.emit(name, total);
                }
            }
            "debounce" => {
                s.c = self.clock + s.a;
                s.d = v;
            }
            _ => self.emit(name, v),
        }
    }

    fn due(&self) -> Option<i64> {
        let timers = self.streams.values().filter(|s| s.kind == "debounce" && s.c > 0).map(|s| s.c);
        timers.chain(self.schedule.first().map(|e| e.tick)).min()
    }

    fn run_to(&mut self, target: i64) -> i64 {
        self.emits = 0;
        while let Some(t) = self.due() {
            if t > target {
                break;
            }
            self.clock = t;
            let names: Vec<String> =
                self.streams.iter().filter(|(_, s)| s.kind == "debounce").map(|(n, _)| n.clone()).collect();
            for name in names {
                let s = self.streams.get_mut(&name).expect("stream");
                if s.c == t {
                    let v = s.d;
                    s.c = 0;
                    s.d = 0;
                    self.emit(&name, v);
                }
            }
            while self.schedule.first().is_some_and(|e| e.tick == t) {
                let e = self.schedule.remove(0);
                self.emit(&e.source, e.value);
            }
        }
        self.clock = target;
        self.emits
    }

    fn derive(&mut self, name: &str, parents: &[&str], kind: &str, check: Result<(), Error>, a: i64, b: i64) -> Result<(), Error> {
        check_name(name)?;
        for p in parents {
            check_name(p)?;
        }
        for p in parents {
            self.stream(p)?;
        }
        if self.streams.contains_key(name) {
            return Err(Error::Conflict(format!("stream {name} exists")));
        }
        check?;
        if self.streams.len() >= MAX {
            return Err(Error::Conflict("too many streams".to_string()));
        }
        let parents = parents.iter().map(|p| p.to_string()).collect();
        self.streams.insert(name.to_string(), Stream::new(kind, parents, a, b));
        Ok(())
    }

    /// The current tick.
    pub fn @@pu_now(&mut self) -> Result<i64, Error> {
        self.run(|c| Ok(c.clock))
    }

    /// Advances the clock by ticks; returns how many events were emitted.
    pub fn @@pu_advance(&mut self, «ticks: i64») -> Result<i64, Error> {
        self.run(|c| {
            if !(0..=LIM - c.clock).contains(&ticks) {
                return Err(Error::Invalid(format!("bad ticks {ticks}")));
            }
            Ok(c.run_to(c.clock + ticks))
        })
    }

    /// Advances the clock to tick; returns how many events were emitted.
    pub fn @@pu_advance_to(&mut self, «tick: i64») -> Result<i64, Error> {
        self.run(|c| {
            if !(c.clock..=LIM).contains(&tick) {
                return Err(Error::Invalid(format!("bad tick {tick}")));
            }
            Ok(c.run_to(tick))
        })
    }

    /// The earliest tick at which something is due.
    pub fn @@pu_next_due(&mut self) -> Result<i64, Error> {
        self.run(|c| c.due().ok_or_else(|| Error::NotFound("nothing is due".to_string())))
    }

    /// Creates a source.
    pub fn @@pu_open_source(&mut self, «name: &str») -> Result<(), Error> {
        self.run(|c| {
            check_name(name)?;
            if c.streams.contains_key(name) {
                return Err(Error::Conflict(format!("stream {name} exists")));
            }
            if c.streams.len() >= MAX {
                return Err(Error::Conflict("too many streams".to_string()));
            }
            c.streams.insert(name.to_string(), Stream::new("source", vec![], 0, 0));
            Ok(())
        })
    }

    /// Emits a value on a source now; returns the event's id.
    pub fn @@pu_publish(&mut self, «source: &str, value: i64») -> Result<i64, Error> {
        self.run(|c| {
            c.source(source)?;
            check_value(value)?;
            if let Some(n) = c.jam.get_mut(source).filter(|n| **n > 0) {
                *n -= 1;
                return Err(Error::Retryable(format!("source {source} is jammed")));
            }
            let id = c.next_event;
            c.emit(source, value);
            Ok(id)
        })
    }

    /// Schedules a value on a source at a later tick.
    pub fn @@pu_schedule(&mut self, «source: &str, tick: i64, value: i64») -> Result<(), Error> {
        self.run(|c| {
            c.source(source)?;
            if !(c.clock + 1..=LIM).contains(&tick) {
                return Err(Error::Invalid(format!("bad tick {tick}")));
            }
            check_value(value)?;
            let i = c.schedule.partition_point(|e| (e.tick, e.source.as_str()) <= (tick, source));
            c.schedule.insert(i, Entry { tick, source: source.to_string(), value });
            Ok(())
        })
    }

    /// A source's scheduled values in firing order, as (tick, value) pairs.
    pub fn @@pu_scheduled(&mut self, «source: &str, start: i64, limit: i64») -> Result<Vec<(i64, i64)>, Error> {
        self.run(|c| {
            c.source(source)?;
            if start < 0 {
                return Err(Error::Invalid(format!("bad start {start}")));
            }
            if !(1..=100).contains(&limit) {
                return Err(Error::Invalid(format!("bad limit {limit}")));
            }
            Ok(c.schedule
                .iter()
                .filter(|e| e.source == source)
                .skip(usize::try_from(start).unwrap_or(usize::MAX))
                .take(limit as usize)
                .map(|e| (e.tick, e.value))
                .collect())
        })
    }

    /// Removes a source's values scheduled for a tick; returns how many.
    pub fn @@pu_cancel_scheduled(&mut self, «source: &str, tick: i64») -> Result<i64, Error> {
        self.run(|c| {
            c.source(source)?;
            let before = c.schedule.len();
            c.schedule.retain(|e| !(e.source == source && e.tick == tick));
            Ok((before - c.schedule.len()) as i64)
        })
    }

    /// Creates a stream of value * factor + offset.
    pub fn @@pu_map(&mut self, «name: &str, parent: &str, factor: i64, offset: i64») -> Result<(), Error> {
        self.run(|c| {
            let check = if !(-1000..=1000).contains(&factor) {
                Err(Error::Invalid(format!("bad factor {factor}")))
            } else {
                check_value(offset)
            };
            c.derive(name, &[parent], "map", check, factor, offset)
        })
    }

    /// Creates a stream of the values with a given remainder.
    pub fn @@pu_filter(&mut self, «name: &str, parent: &str, modulus: i64, remainder: i64») -> Result<(), Error> {
        self.run(|c| {
            let check = if !(1..=1000).contains(&modulus) {
                Err(Error::Invalid(format!("bad modulus {modulus}")))
            } else if !(0..modulus).contains(&remainder) {
                Err(Error::Invalid(format!("bad remainder {remainder}")))
            } else {
                Ok(())
            };
            c.derive(name, &[parent], "filter", check, modulus, remainder)
        })
    }

    /// Creates a stream of sums of size values.
    pub fn @@pu_window(&mut self, «name: &str, parent: &str, size: i64») -> Result<(), Error> {
        self.run(|c| {
            let check =
                if (1..=100).contains(&size) { Ok(()) } else { Err(Error::Invalid(format!("bad size {size}"))) };
            c.derive(name, &[parent], "window", check, size, 0)
        })
    }

    /// Creates a stream that emits a value after quiet ticks without another.
    pub fn @@pu_debounce(&mut self, «name: &str, parent: &str, quiet: i64») -> Result<(), Error> {
        self.run(|c| {
            let check =
                if (1..=1000).contains(&quiet) { Ok(()) } else { Err(Error::Invalid(format!("bad quiet {quiet}"))) };
            c.derive(name, &[parent], "debounce", check, quiet, 0)
        })
    }

    /// Creates a stream of every value of two parents.
    pub fn @@pu_merge(&mut self, «name: &str, left: &str, right: &str») -> Result<(), Error> {
        self.run(|c| {
            let check = if left == right {
                Err(Error::Invalid("a merge needs two different parents".to_string()))
            } else {
                Ok(())
            };
            c.derive(name, &[left, right], "merge", check, 0, 0)
        })
    }

    /// Every stream's name, ascending.
    pub fn @@pu_streams(&mut self) -> Result<Vec<String>, Error> {
        self.run(|c| Ok(c.streams.keys().cloned().collect()))
    }

    /// A stream's kind.
    pub fn @@pu_kind(&mut self, «stream: &str») -> Result<String, Error> {
        self.run(|c| Ok(c.stream(stream)?.kind.clone()))
    }

    /// The streams a stream is derived from.
    pub fn @@pu_parents(&mut self, «stream: &str») -> Result<Vec<String>, Error> {
        self.run(|c| Ok(c.stream(stream)?.parents.clone()))
    }

    /// The streams derived directly from a stream, ascending.
    pub fn @@pu_children(&mut self, «stream: &str») -> Result<Vec<String>, Error> {
        self.run(|c| {
            c.stream(stream)?;
            Ok(c.children(stream))
        })
    }

    /// How many events a stream has emitted.
    pub fn @@pu_emitted(&mut self, «stream: &str») -> Result<i64, Error> {
        self.run(|c| Ok(c.stream(stream)?.emitted))
    }

    /// Deletes a stream with its scheduled values.
    pub fn @@pu_drop_stream(&mut self, «stream: &str») -> Result<(), Error> {
        self.run(|c| {
            c.stream(stream)?;
            if !c.children(stream).is_empty() {
                return Err(Error::Conflict(format!("streams are derived from {stream}")));
            }
            if c.subs.values().any(|s| s.stream == stream) {
                return Err(Error::Conflict(format!("{stream} has subscriptions")));
            }
            c.streams.remove(stream);
            c.jam.remove(stream);
            c.schedule.retain(|e| e.source != stream);
            Ok(())
        })
    }

    /// Subscribes a callback to a stream; returns the subscription's id.
    pub fn @@pu_subscribe(&mut self, «stream: &str, callback: Callback») -> Result<i64, Error> {
        self.run(|c| {
            c.stream(stream)?;
            if c.subs.len() >= MAX {
                return Err(Error::Conflict("too many subscriptions".to_string()));
            }
            let id = c.next_sub;
            c.next_sub += 1;
            c.subs.insert(id, Sub { stream: stream.to_string(), cb: Some(callback), ..Sub::default() });
            Ok(id)
        })
    }

    /// Deletes a subscription that holds no events.
    pub fn @@pu_unsubscribe(&mut self, «sub: i64») -> Result<(), Error> {
        self.run(|c| {
            let s = c.sub(sub)?;
            if !(s.pending.is_empty() && s.dead.is_empty() && s.backlog.is_empty()) {
                return Err(Error::Conflict(format!("subscription {sub} still holds events")));
            }
            c.subs.remove(&sub);
            Ok(())
        })
    }

    /// Attaches a callback and delivers the backlog to it; returns how many it handled.
    pub fn @@pu_attach(&mut self, «sub: i64, callback: Callback») -> Result<i64, Error> {
        self.run(|c| {
            let s = c.sub(sub)?;
            if s.cb.is_some() {
                return Err(Error::Conflict(format!("subscription {sub} is attached")));
            }
            s.cb = Some(callback);
            let backlog = std::mem::take(&mut s.backlog);
            Ok(backlog.into_iter().filter(|ev| deliver(s, *ev)).count() as i64)
        })
    }

    /// Detaches a subscription's callback.
    pub fn @@pu_detach(&mut self, «sub: i64») -> Result<(), Error> {
        self.run(|c| {
            let s = c.sub(sub)?;
            if s.cb.take().is_none() {
                return Err(Error::Conflict(format!("subscription {sub} is detached")));
            }
            Ok(())
        })
    }

    /// Every subscription's id, ascending.
    pub fn @@pu_subscriptions(&mut self) -> Result<Vec<i64>, Error> {
        self.run(|c| Ok(c.subs.keys().copied().collect()))
    }

    /// The name of the stream a subscription is on.
    pub fn @@pu_target(&mut self, «sub: i64») -> Result<String, Error> {
        self.run(|c| Ok(c.sub(sub)?.stream.clone()))
    }

    /// Whether a callback is attached.
    pub fn @@pu_attached(&mut self, «sub: i64») -> Result<bool, Error> {
        self.run(|c| Ok(c.sub(sub)?.cb.is_some()))
    }

    /// Pending events with an id after `after`, ascending, at most limit.
    pub fn @@pu_pending(&mut self, «sub: i64, after: i64, limit: i64») -> Result<Vec<Event>, Error> {
        self.run(|c| page(&c.sub(sub)?.pending, after, limit))
    }

    /// Acknowledges the pending events with an id up to through; returns how many.
    pub fn @@pu_ack(&mut self, «sub: i64, through: i64») -> Result<i64, Error> {
        self.run(|c| {
            let s = c.sub(sub)?;
            let before = s.pending.len();
            s.pending.retain(|e| e.id > through);
            Ok((before - s.pending.len()) as i64)
        })
    }

    /// Moves one pending event to the dead letters.
    pub fn @@pu_nack(&mut self, «sub: i64, event: i64») -> Result<(), Error> {
        self.run(|c| {
            let s = c.sub(sub)?;
            let Some(i) = s.pending.iter().position(|e| e.id == event) else {
                return Err(Error::NotFound(format!("event {event} is not pending")));
            };
            let ev = s.pending.remove(i);
            insert(&mut s.dead, ev);
            Ok(())
        })
    }

    /// Dead letters with an id after `after`, ascending, at most limit.
    pub fn @@pu_dead_letters(&mut self, «sub: i64, after: i64, limit: i64») -> Result<Vec<Event>, Error> {
        self.run(|c| page(&c.sub(sub)?.dead, after, limit))
    }

    /// Hands the dead letters to the callback again; returns how many it handled.
    pub fn @@pu_redrive(&mut self, «sub: i64») -> Result<i64, Error> {
        self.run(|c| {
            let s = c.sub(sub)?;
            if s.cb.is_none() {
                return Err(Error::Conflict(format!("subscription {sub} is detached")));
            }
            if s.stall > 0 {
                s.stall -= 1;
                return Err(Error::Retryable(format!("subscription {sub} is stalled")));
            }
            let dead = std::mem::take(&mut s.dead);
            Ok(dead.into_iter().filter(|ev| deliver(s, *ev)).count() as i64)
        })
    }

    /// Discards the dead letters; returns how many.
    pub fn @@pu_purge(&mut self, «sub: i64») -> Result<i64, Error> {
        self.run(|c| Ok(std::mem::take(&mut c.sub(sub)?.dead).len() as i64))
    }

    /// Backlog events with an id after `after`, ascending, at most limit.
    pub fn @@pu_backlog(&mut self, «sub: i64, after: i64, limit: i64») -> Result<Vec<Event>, Error> {
        self.run(|c| page(&c.sub(sub)?.backlog, after, limit))
    }

    /// Discards the backlog; returns how many events it held.
    pub fn @@pu_skip_backlog(&mut self, «sub: i64») -> Result<i64, Error> {
        self.run(|c| Ok(std::mem::take(&mut c.sub(sub)?.backlog).len() as i64))
    }
}

/// Hands one event to a subscription: its callback if attached, else its backlog.
fn deliver(sub: &mut Sub, ev: Event) -> bool {
    match sub.cb.as_mut() {
        None => {
            sub.backlog.push(ev);
            false
        }
        Some(cb) => {
            let ok = cb(&ev);
            insert(if ok { &mut sub.pending } else { &mut sub.dead }, ev);
            ok
        }
    }
}

/// Loads the store. Not counted as a call.
pub fn connect() -> Client {
    let text = std::fs::read_to_string(FIXTURE).unwrap_or_default();
    let mut c = Client {
        clock: 0,
        next_event: 1,
        next_sub: 1,
        streams: BTreeMap::new(),
        subs: BTreeMap::new(),
        jam: BTreeMap::new(),
        schedule: Vec::new(),
        save: Some(STATE),
        calls: 0,
        emits: 0,
    };
    c.parse(&text);
    c
}
