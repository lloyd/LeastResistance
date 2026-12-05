mod kvtape;
mod pulse;

use kvtape::Error as KvError;
use pulse::{Error as PuError, Event};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const UPTO: &str = "upto";
const PAGE: i64 = 100;

fn pulse_kind(e: &PuError) -> &'static str {
    match e {
        PuError::Invalid(_) => "invalid",
        PuError::NotFound(_) => "not_found",
        PuError::Conflict(_) => "conflict",
        PuError::Retryable(_) => "retryable",
    }
}

fn tape_kind(e: &KvError) -> &'static str {
    match e {
        KvError::Invalid(_) => "invalid",
        KvError::NotFound(_) => "not_found",
        KvError::Conflict(_) => "conflict",
    }
}

fn event_key(id: i64) -> String {
    format!("e:{id:010}")
}

/// Repeats f while it fails with retryable.
fn retried(events: &mut pulse::Client, mut f: impl FnMut(&mut pulse::Client) -> Result<i64, PuError>) -> Result<i64, PuError> {
    loop {
        match f(events) {
            Err(PuError::Retryable(_)) => {}
            r => return r,
        }
    }
}

struct Archiver {
    events: pulse::Client,
    tapes: kvtape::Client,
    batch_size: usize,
}

impl Archiver {
    /// Removes the event puts after the watermark; returns how many.
    fn drop_tail(&mut self, tape: &str, watermark: i64) -> i64 {
        let mut tail = 0;
        let mut after = event_key(watermark);
        loop {
            let got = self.tapes.@@scan(«tape, "e:", &after, PAGE»).unwrap();
            tail += got.len() as i64;
            match got.last() {
                Some((key, _)) if got.len() as i64 == PAGE => after = key.clone(),
                _ => break,
            }
        }
        if tail > 0 {
            let end = self.tapes.@@records(«tape»).unwrap() - tail;
            self.tapes.@@rewind(«tape, end»).unwrap();
        }
        tail
    }

    fn pending_events(&mut self, sub: i64) -> Vec<Event> {
        let mut items = Vec::new();
        let mut after = 0;
        loop {
            let got = self.events.@@pu_pending(«sub, after, PAGE»).unwrap();
            let full = got.len() as i64 == PAGE;
            after = got.last().map_or(after, |e| e.id);
            items.extend(got);
            if !full {
                return items;
            }
        }
    }

    /// Attaches the subscription and makes sure the tape exists; the kind of
    /// failure otherwise.
    fn prepare(&mut self, sub: i64, tape: &str) -> Result<(), &'static str> {
        self.events.@@pu_attach(«sub, Box::new(|_: &Event| true)»).map_err(|e| pulse_kind(&e))?;
        match self.tapes.@@open(«tape») {
            Err(KvError::NotFound(_)) => self.tapes.@@create(«tape»),
            r => r,
        }
        .map_err(|e| tape_kind(&e))
    }

    /// The text after "SUB: " and how many events were written.
    fn drain(&mut self, sub: i64, tape: &str) -> (String, usize) {
        if let Err(kind) = self.prepare(sub, tape) {
            return (kind.to_string(), 0);
        }
        if !self.events.@@pu_dead_letters(«sub, 0, 1»).unwrap().is_empty() {
            retried(&mut self.events, |c| c.@@pu_redrive(«sub»)).unwrap();
        }
        let mut watermark = match self.tapes.@@get(«tape, UPTO») {
            Ok(v) => v,
            Err(KvError::NotFound(_)) => 0,
            Err(e) => panic!("{e}"),
        };
        let dropped = self.drop_tail(tape, watermark);
        let (old, fresh): (Vec<Event>, Vec<Event>) = self.pending_events(sub).into_iter().partition(|e| e.id <= watermark);
        let mut acked = 0;
        if !old.is_empty() {
            acked += self.events.@@pu_ack(«sub, watermark»).unwrap();
        }
        for batch in fresh.chunks(self.batch_size) {
            for e in batch {
                self.tapes.@@put(«tape, &event_key(e.id), e.value»).unwrap();
            }
            watermark = batch[batch.len() - 1].id;
            self.tapes.@@put(«tape, UPTO, watermark»).unwrap();
            acked += self.events.@@pu_ack(«sub, watermark»).unwrap();
        }
        (format!("dropped {dropped} wrote {} acked {acked} at {watermark}", fresh.len()), fresh.len())
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let lines: Vec<Vec<&str>> =
        input.lines().map(|l| l.split_whitespace().collect::<Vec<_>>()).filter(|f| !f.is_empty()).collect();
    let mut a = Archiver { events: pulse::connect(), tapes: kvtape::connect(), batch_size: lines[0][1].parse().unwrap() };
    let source = lines[1][1];
    let mut out = String::new();
    let mut total = 0;
    for f in &lines[2..] {
        let (text, wrote) = a.drain(f[1].parse().unwrap(), f[2]);
        writeln!(out, "{}: {text}", f[1]).unwrap();
        total += wrote;
        if wrote == 0 {
            continue;
        }
        let n = wrote as i64;
        match retried(&mut a.events, |c| c.@@pu_publish(«source, n»)) {
            Ok(id) => writeln!(out, "notified {id}").unwrap(),
            Err(e) => writeln!(out, "notify {}", pulse_kind(&e)).unwrap(),
        }
    }
    writeln!(out, "archived {total}").unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
