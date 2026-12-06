mod docweave;
mod kvtape;
mod pulse;

use docweave::{Builder, Error as DwError};
use kvtape::Error as KvError;
use pulse::{Error as PuError, Event};
use std::cell::Cell;
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};
use std::rc::Rc;

const PAGE: i64 = 100;
const TRIES: usize = 3;
const NEXT: &str = "next";

fn pu_kind(e: &PuError) -> &'static str {
    match e {
        PuError::Invalid(_) => "invalid",
        PuError::NotFound(_) => "not_found",
        PuError::Conflict(_) => "conflict",
        PuError::Retryable(_) => "retryable",
    }
}

fn dw_kind(e: &DwError) -> &'static str {
    match e {
        DwError::Invalid(_) => "invalid",
        DwError::NotFound(_) => "not_found",
        DwError::Conflict(_) => "conflict",
        DwError::Nesting(_) => "nesting",
        DwError::Broken(_) => "broken",
        DwError::Busy(_) => "busy",
    }
}

fn kv_kind(e: &KvError) -> &'static str {
    match e {
        KvError::Invalid(_) => "invalid",
        KvError::NotFound(_) => "not_found",
        KvError::Conflict(_) => "conflict",
    }
}

struct Watch {
    sub: i64,
    floor: i64,
    label: String,
    /// Shared with the handler, which outlives any borrow of the watch.
    rejected: Rc<Cell<i64>>,
}

struct Config {
    tape: String,
    prefix: String,
    index: String,
    source: String,
    size: i64,
    first: i64,
    until: i64,
    watches: Vec<Watch>,
}

fn parse(text: &str) -> Config {
    let mut cfg = Config {
        tape: String::new(),
        prefix: String::new(),
        index: String::new(),
        source: String::new(),
        size: 0,
        first: 0,
        until: 0,
        watches: Vec::new(),
    };
    for line in text.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        match f.first() {
            Some(&"tape") => cfg.tape = f[1].to_string(),
            Some(&"reports") => cfg.prefix = f[1].to_string(),
            Some(&"index") => cfg.index = f[1].to_string(),
            Some(&"window") => {
                cfg.size = f[1].parse().unwrap();
                cfg.first = f[2].parse().unwrap();
                cfg.until = f[3].parse().unwrap();
            }
            Some(&"notify") => cfg.source = f[1].to_string(),
            Some(&"follow") => cfg.watches.push(Watch {
                sub: f[1].parse().unwrap(),
                floor: f[2].parse().unwrap(),
                label: line.splitn(4, ' ').nth(3).unwrap_or("").to_string(),
                rejected: Rc::new(Cell::new(0)),
            }),
            _ => {}
        }
    }
    cfg
}

fn window_prefix(end: i64) -> String {
    format!("w:{end:012}:")
}

fn sum(evs: &[Event]) -> i64 {
    evs.iter().map(|e| e.value).sum()
}

/// Builds a document with a fresh builder from start, running body on it,
/// and commits; returns what the commit returned or the failure that ended
/// the attempt.
fn weave(
    mut start: impl FnMut() -> Result<Builder, DwError>,
    body: impl Fn(&mut Builder) -> Result<(), DwError>,
) -> Result<i64, DwError> {
    let mut build = 1;
    loop {
        let mut b = start().unwrap();
        if let Err(e) = body(&mut b) {
            b.@@dw_abandon().unwrap();
            if matches!(e, DwError::Broken(_)) && build < TRIES {
                build += 1;
                continue;
            }
            return Err(e);
        }
        let mut attempt = 1;
        loop {
            match b.@@dw_commit() {
                Ok(made) => return Ok(made),
                Err(DwError::Busy(_)) if attempt < TRIES => attempt += 1,
                Err(e) => {
                    b.@@dw_abandon().unwrap();
                    return Err(e);
                }
            }
        }
    }
}

struct Window<'a> {
    watch: &'a Watch,
    events: Vec<Event>,
}

fn report_body(b: &mut Builder, start: i64, end: i64, report: &[Window]) -> Result<(), DwError> {
    b.@@dw_attr(«"from", &start.to_string()»)?;
    b.@@dw_attr(«"to", &end.to_string()»)?;
    for r in report.iter().filter(|r| !r.events.is_empty()) {
        b.@@dw_open_section(«&r.watch.label»)?;
        b.@@dw_attr(«"sub", &r.watch.sub.to_string()»)?;
        b.@@dw_open_list(«false»)?;
        for e in &r.events {
            let text = format!("#{} at {}: {}", e.id, e.tick, e.value);
            b.@@dw_item(«&text»)?;
        }
        b.@@dw_close_list()?;
        let total = format!("total {}", sum(&r.events));
        b.@@dw_para(«&total»)?;
        b.@@dw_close_section()?;
    }
    Ok(())
}

fn count_events(report: &[Window]) -> i64 {
    report.iter().map(|r| r.events.len() as i64).sum()
}

struct Digest {
    cfg: Config,
    events: pulse::Client,
    docs: docweave::Client,
    tapes: kvtape::Client,
    out: String,
    clock: i64,
}

impl Digest {
    fn redrive(&mut self, sub: i64) -> String {
        for _ in 0..TRIES {
            match self.events.@@pu_redrive(«sub») {
                Ok(moved) => return format!("redrove {moved}"),
                Err(PuError::Retryable(_)) => {}
                Err(e) => panic!("{e}"),
            }
        }
        "stalled".to_string()
    }

    /// The indexes of the watches that attached.
    fn attach(&mut self) -> Vec<usize> {
        let mut attached = Vec::new();
        for i in 0..self.cfg.watches.len() {
            let w = &self.cfg.watches[i];
            let (sub, floor, rejected) = (w.sub, w.floor, Rc::clone(&w.rejected));
            let handler: pulse::Callback = Box::new(move |ev: &Event| {
                if ev.value >= floor {
                    return true;
                }
                rejected.set(rejected.get() + 1);
                false
            });
            let handled = match self.events.@@pu_attach(«sub, handler») {
                Ok(n) => n,
                Err(e) => {
                    writeln!(self.out, "{sub}: {}", pu_kind(&e)).unwrap();
                    continue;
                }
            };
            let mut text = format!("{sub}: attached {handled}");
            if !self.events.@@pu_dead_letters(«sub, 0, 1»).unwrap().is_empty() {
                text += " ";
                text += &self.redrive(sub);
            }
            writeln!(self.out, "{text}").unwrap();
            attached.push(i);
        }
        attached
    }

    /// The pending events up to tick end, reading no further than needed.
    fn due(&mut self, sub: i64, end: i64) -> Vec<Event> {
        let mut got = Vec::new();
        let mut after = 0;
        loop {
            let page = self.events.@@pu_pending(«sub, after, PAGE»).unwrap();
            got.extend(page.iter().filter(|e| e.tick <= end));
            match page.last() {
                Some(last) if page.len() as i64 == PAGE && last.tick <= end => after = last.id,
                _ => return got,
            }
        }
    }

    fn record(tapes: &mut kvtape::Client, tape: &str, end: i64, report: &[Window]) {
        let prefix = window_prefix(end);
        let live: HashMap<String, i64> = tapes.@@scan(«tape, &prefix, "", PAGE»).unwrap().into_iter().collect();
        let mut want = vec![(format!("{prefix}count"), count_events(report))];
        for r in report.iter().filter(|r| !r.events.is_empty()) {
            want.push((format!("{prefix}sub:{}", r.watch.sub), sum(&r.events)));
        }
        for (key, value) in want {
            if live.get(&key) != Some(&value) {
                tapes.@@put(«tape, &key, value»).unwrap();
            }
        }
        tapes.@@put(«tape, NEXT, end»).unwrap();
    }

    fn windows(&mut self, attached: &[usize], mut start: i64) -> (i64, i64) {
        let (mut done, mut total) = (0, 0);
        while start + self.cfg.size <= self.cfg.until {
            let end = start + self.cfg.size;
            if self.clock < end {
                self.events.@@pu_advance_to(«end»).unwrap();
                self.clock = end;
            }
            let subs: Vec<i64> = attached.iter().map(|&i| self.cfg.watches[i].sub).collect();
            let due: Vec<Vec<Event>> = subs.iter().map(|&sub| self.due(sub, end)).collect();
            let report: Vec<Window> = attached
                .iter()
                .zip(&due)
                .map(|(&i, evs)| Window {
                    watch: &self.cfg.watches[i],
                    events: evs.iter().filter(|e| e.tick > start).copied().collect(),
                })
                .collect();
            let name = format!("{}{end}", self.cfg.prefix);
            let docs = &mut self.docs;
            let made = docs.@@dw_exists(«&name»).and_then(|exists| {
                if exists {
                    return Ok(None);
                }
                let begin = || docs.@@dw_begin(«&name»);
                weave(begin, |b| report_body(b, start, end, &report)).map(Some)
            });
            let how = match made {
                Ok(Some(n)) => format!("made {n}"),
                Ok(None) => "kept".to_string(),
                Err(e) => {
                    writeln!(self.out, "{end}: {}", dw_kind(&e)).unwrap();
                    break;
                }
            };
            Self::record(&mut self.tapes, &self.cfg.tape, end, &report);
            let mut acked = 0;
            for (sub, evs) in subs.iter().zip(&due) {
                if let Some(last) = evs.last() {
                    acked += self.events.@@pu_ack(«*sub, last.id»).unwrap();
                }
            }
            let count = count_events(&report);
            writeln!(self.out, "{end}: {name} {how} events {count} acked {acked}").unwrap();
            done += 1;
            total += count;
            start = end;
        }
        (done, total)
    }

    /// The root of the existing index and the END of the last window it lists.
    fn listed_upto(&mut self, name: &str) -> (i64, i64) {
        let root = self.docs.@@dw_root(«name»).unwrap();
        let kids = self.docs.@@dw_children(«name, root»).unwrap();
        let Some(&last) = kids.last() else {
            return (root, 0);
        };
        match self.docs.@@dw_get_attr(«name, last, "to"») {
            Ok(to) => (root, to.parse().unwrap()),
            Err(DwError::NotFound(_)) => (root, 0),
            Err(e) => panic!("{e}"),
        }
    }

    fn recorded_after(&mut self, upto: i64) -> Vec<(i64, i64)> {
        let mut found = Vec::new();
        let mut after = String::new();
        loop {
            let page = self.tapes.@@scan(«&self.cfg.tape, "w:", &after, PAGE»).unwrap();
            for (key, value) in &page {
                let end: i64 = key[2..14].parse().unwrap();
                if key.ends_with(":count") && end > upto {
                    found.push((end, *value));
                }
            }
            if (page.len() as i64) < PAGE {
                return found;
            }
            after = page.last().unwrap().0.clone();
        }
    }

    fn index(&mut self) {
        let name = self.cfg.index.clone();
        let exists = match self.docs.@@dw_exists(«&name») {
            Ok(exists) => exists,
            Err(e) => {
                writeln!(self.out, "index: {}", dw_kind(&e)).unwrap();
                return;
            }
        };
        let (root, upto) = if exists { self.listed_upto(&name) } else { (0, 0) };
        let fresh = self.recorded_after(upto);
        if fresh.is_empty() {
            writeln!(self.out, "index {name} added 0").unwrap();
            return;
        }
        let docs = &mut self.docs;
        let start = || {
            if exists {
                docs.@@dw_graft(«&name, root, -1»)
            } else {
                docs.@@dw_begin(«&name»)
            }
        };
        let body = |b: &mut Builder| -> Result<(), DwError> {
            for (end, n) in &fresh {
                let (to, text) = (end.to_string(), format!("{end}: {n} events"));
                b.@@dw_open_para()?;
                b.@@dw_attr(«"to", &to»)?;
                b.@@dw_plain(«&text»)?;
                b.@@dw_close_para()?;
            }
            Ok(())
        };
        match weave(start, body) {
            Ok(_) => writeln!(self.out, "index {name} added {}", fresh.len()).unwrap(),
            Err(e) => writeln!(self.out, "index: {}", dw_kind(&e)).unwrap(),
        }
    }

    fn notify(&mut self, count: i64) {
        for _ in 0..TRIES {
            match self.events.@@pu_publish(«&self.cfg.source, count») {
                Ok(id) => {
                    writeln!(self.out, "notified {id}").unwrap();
                    return;
                }
                Err(PuError::Retryable(_)) => {}
                Err(e) => {
                    writeln!(self.out, "notify {}", pu_kind(&e)).unwrap();
                    return;
                }
            }
        }
        writeln!(self.out, "notify retryable").unwrap();
    }

    fn run(&mut self) {
        let tape = self.cfg.tape.clone();
        let ready = match self.tapes.@@open(«&tape») {
            Err(KvError::NotFound(_)) => self.tapes.@@create(«&tape»),
            r => r,
        };
        if let Err(e) = ready {
            writeln!(self.out, "tape: {}", kv_kind(&e)).unwrap();
            return;
        }
        let start = match self.tapes.@@get(«&tape, NEXT») {
            Ok(v) => v,
            Err(KvError::NotFound(_)) => self.cfg.first,
            Err(e) => panic!("{e}"),
        };
        writeln!(self.out, "start {start}").unwrap();
        self.clock = self.events.@@pu_now().unwrap();
        let attached = self.attach();
        let (done, total) = self.windows(&attached, start);
        self.index();
        if total > 0 {
            self.notify(total);
        }
        let rejected: i64 = attached.iter().map(|&i| self.cfg.watches[i].rejected.get()).sum();
        writeln!(self.out, "reported {done} windows {total} events rejected {rejected}").unwrap();
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut d = Digest {
        cfg: parse(&input),
        events: pulse::connect(),
        docs: docweave::connect(),
        tapes: kvtape::connect(),
        out: String::new(),
        clock: 0,
    };
    d.run();
    io::stdout().write_all(d.out.as_bytes()).unwrap();
}
