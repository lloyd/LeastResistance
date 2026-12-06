mod cronicle;
mod kvtape;
mod quant;

use cronicle::{Booking, Error as CrError};
use kvtape::Error as KvError;
use quant::{Error as QuError, Quantity};
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const PAGE: i64 = 100;
const BOOKINGS: i64 = 20;
const TRIES: usize = 3;
const AHEAD: i64 = 100000;

fn qu_kind(e: &QuError) -> &'static str {
    match e {
        QuError::Invalid(_) => "invalid",
        QuError::NotFound(_) => "not_found",
        QuError::Conflict(_) => "conflict",
        QuError::Denied(_) => "denied",
        QuError::Busy(_) => "busy",
        QuError::Mismatch(_) => "mismatch",
        QuError::Inexact(_) => "inexact",
        QuError::Insufficient(_) => "insufficient",
        QuError::Overflow(_) => "overflow",
        QuError::Full(_) => "full",
    }
}

fn cr_kind(e: &CrError) -> &'static str {
    match e {
        CrError::Invalid(_) => "invalid",
        CrError::NotFound(_) => "not_found",
        CrError::Conflict(_) => "conflict",
        CrError::Blocked(_) => "blocked",
        CrError::Outside(_) => "outside",
        CrError::Refused(_) => "refused",
    }
}

fn kv_kind(e: &KvError) -> &'static str {
    match e {
        KvError::Invalid(_) => "invalid",
        KvError::NotFound(_) => "not_found",
        KvError::Conflict(_) => "conflict",
    }
}

/// Runs a register write, retrying busy; returns the failure that stopped
/// it for good.
fn retried(mut write: impl FnMut() -> Result<(), QuError>) -> Option<&'static str> {
    let mut last = None;
    for _ in 0..TRIES {
        match write() {
            Ok(()) => return None,
            Err(QuError::Busy(_)) => last = Some("busy"),
            Err(e) => return Some(qu_kind(&e)),
        }
    }
    last
}

fn odd_failure(e: &QuError) -> bool {
    matches!(e, QuError::Inexact(_) | QuError::Overflow(_))
}

#[derive(Default)]
struct Counts {
    checked: i64,
    due: i64,
    booked: i64,
    adopted: i64,
    serviced: i64,
    retired: i64,
}

struct Fleet {
    meters: quant::Client,
    calendar: cronicle::Client,
    tapes: kvtape::Client,
    tape: String,
    now: i64,
    /// Each resource's bookings from now on, or the kind of failure that
    /// stopped the read.
    held: HashMap<String, Result<Vec<Booking>, &'static str>>,
    counts: Counts,
    out: String,
}

impl Fleet {
    fn key(&mut self, name: &str) -> Result<Option<i64>, &'static str> {
        match self.tapes.@@get(«&self.tape, name») {
            Ok(v) => Ok(Some(v)),
            Err(KvError::NotFound(_)) => Ok(None),
            Err(e) => Err(kv_kind(&e)),
        }
    }

    fn read_bookings(&mut self, resource: &str) -> Result<Vec<Booking>, &'static str> {
        let mut got = Vec::new();
        let mut since = self.now;
        let till = self.now + AHEAD;
        loop {
            let page = self.calendar.@@cr_bookings(«resource, since, till, BOOKINGS»).map_err(|e| cr_kind(&e))?;
            let full = page.len() as i64 == BOOKINGS;
            if let Some(last) = page.last() {
                since = last.start + 1;
            }
            got.extend(page);
            if !full {
                return Ok(got);
            }
        }
    }

    /// Adds one reading to the total; None when the reading is odd.
    fn add_reading(&mut self, total: &Quantity, reading: &Quantity) -> Result<Option<Quantity>, &'static str> {
        match self.meters.@@qu_add(«total, reading») {
            Ok(sum) => return Ok(Some(sum)),
            Err(QuError::Inexact(_)) => {}
            Err(QuError::Overflow(_)) => return Ok(None),
            Err(e) => return Err(qu_kind(&e)),
        }
        let unit = reading.unit.as_str();
        let sum = self
            .meters
            .@@qu_convert(«total, unit, "exact"»)
            .and_then(|finer| self.meters.@@qu_add(«&finer, reading»));
        match sum {
            Ok(sum) => Ok(Some(sum)),
            Err(e) if odd_failure(&e) => Ok(None),
            Err(e) => Err(qu_kind(&e)),
        }
    }

    /// The sum of the readings from start on, and how many were odd.
    fn usage(&mut self, series: &str, mut start: i64, unit: &str) -> Result<(Quantity, i64), &'static str> {
        let mut total = Quantity::new(0, unit);
        let mut odd = 0;
        loop {
            let page = match self.meters.@@qu_readings(«series, start, PAGE») {
                Ok(page) => page,
                Err(QuError::NotFound(_)) => return Ok((total, odd)),
                Err(e) => return Err(qu_kind(&e)),
            };
            for reading in &page {
                match self.add_reading(&total, reading)? {
                    Some(sum) => total = sum,
                    None => odd += 1,
                }
            }
            if (page.len() as i64) < PAGE {
                return Ok((total, odd));
            }
            start += page.len() as i64;
        }
    }

    fn serviced(&mut self, name: &str, series: &str) -> i64 {
        let length = match self.meters.@@qu_series_length(«series») {
            Ok(n) => n,
            Err(QuError::NotFound(_)) => 0,
            Err(e) => panic!("{e}"),
        };
        self.tapes.@@put(«&self.tape, &format!("from:{name}"), length»).unwrap();
        self.tapes.@@remove(«&self.tape, &format!("job:{name}")»).unwrap();
        length
    }

    fn book(&mut self, name: &str, resource: &str, length: i64) -> String {
        if !self.held.contains_key(resource) {
            let read = self.read_bookings(resource);
            self.held.insert(resource.to_string(), read);
        }
        let adopt = match &self.held[resource] {
            Err(kind) => return format!("unbooked {kind}"),
            Ok(list) => list.iter().find(|b| b.who == name).map(|b| b.id),
        };
        let job = format!("job:{name}");
        if let Some(id) = adopt {
            self.tapes.@@put(«&self.tape, &job, id»).unwrap();
            self.counts.adopted += 1;
            return format!("adopted {id}");
        }
        let start = match self.calendar.@@cr_first_fit(«resource, self.now, length») {
            Ok(start) => start,
            Err(CrError::NotFound(_)) => return "unbooked full".to_string(),
            Err(e) => return format!("unbooked {}", cr_kind(&e)),
        };
        let stop = start + length;
        let mut attempt = 1;
        let id = loop {
            match self.calendar.@@cr_book(«resource, start, stop, name») {
                Ok(id) => break id,
                Err(CrError::Refused(_)) if attempt < TRIES => attempt += 1,
                Err(e) => return format!("unbooked {}", cr_kind(&e)),
            }
        };
        if let Some(Ok(list)) = self.held.get_mut(resource) {
            list.push(Booking { id, resource: resource.to_string(), start, stop, who: name.to_string() });
        }
        self.tapes.@@put(«&self.tape, &job, id»).unwrap();
        self.counts.booked += 1;
        format!("booked {id}")
    }

    fn machine(&mut self, f: &[&str]) -> Result<String, &'static str> {
        let (name, series, resource, unit) = (f[1], f[2], f[3], f[5]);
        let amount: i64 = f[4].parse().unwrap();
        let length: i64 = f[6].parse().unwrap();
        let interval = self.meters.@@qu_make(«amount, unit»).map_err(|e| qu_kind(&e))?;
        let mut start = self.key(&format!("from:{name}"))?.unwrap_or(0);
        let mut job = self.key(&format!("job:{name}"))?;
        if let Some(id) = job {
            match self.calendar.@@cr_booking(«id») {
                Err(CrError::NotFound(_)) => {
                    self.tapes.@@remove(«&self.tape, &format!("job:{name}")»).unwrap();
                    job = None;
                }
                Err(e) => panic!("{e}"),
                Ok(b) if b.stop <= self.now => {
                    start = self.serviced(name, series);
                    writeln!(self.out, "{name}: serviced {id}").unwrap();
                    self.counts.serviced += 1;
                    job = None;
                }
                Ok(_) => {}
            }
        }
        let (total, odd) = self.usage(series, start, &interval.unit)?;
        let due = self.meters.@@qu_compare(«&total, &interval»).unwrap() >= 0;
        let register = format!("use_{name}");
        let meters = &mut self.meters;
        let unsaved = retried(|| meters.@@qu_store(«&register, &total»));
        let status = match job {
            Some(id) => format!("waiting {id}"),
            None if !due => "ok".to_string(),
            None => {
                self.counts.due += 1;
                self.book(name, resource, length)
            }
        };
        self.counts.checked += 1;
        let mut text = format!("{status} {} {} of {} {}", total.amount, total.unit, interval.amount, interval.unit);
        if odd > 0 {
            write!(text, " odd {odd}").unwrap();
        }
        if let Some(kind) = unsaved {
            write!(text, " unsaved {kind}").unwrap();
        }
        Ok(text)
    }

    fn retire(&mut self, name: &str) -> Result<String, &'static str> {
        let job = self.key(&format!("job:{name}"))?;
        let mut text = "retired".to_string();
        if let Some(id) = job {
            match self.calendar.@@cr_cancel(«id») {
                Ok(()) => write!(text, " cancelled {id}").unwrap(),
                Err(CrError::NotFound(_)) => {}
                Err(e) => panic!("{e}"),
            }
            for list in self.held.values_mut().flatten() {
                list.retain(|b| b.id != id);
            }
            self.tapes.@@remove(«&self.tape, &format!("job:{name}")»).unwrap();
        }
        match self.tapes.@@remove(«&self.tape, &format!("from:{name}")») {
            Ok(_) | Err(KvError::NotFound(_)) => {}
            Err(e) => panic!("{e}"),
        }
        let register = format!("use_{name}");
        let meters = &mut self.meters;
        let unsaved = retried(|| match meters.@@qu_clear(«&register») {
            Err(QuError::NotFound(_)) => Ok(()),
            r => r,
        });
        if let Some(kind) = unsaved {
            write!(text, " unsaved {kind}").unwrap();
        }
        self.counts.retired += 1;
        Ok(text)
    }

    fn run(&mut self, today: &str, rows: &[Vec<&str>]) {
        let tape = self.tape.clone();
        let ready = match self.tapes.@@open(«&tape») {
            Err(KvError::NotFound(_)) => self.tapes.@@create(«&tape»),
            r => r,
        };
        if let Err(e) = ready {
            writeln!(self.out, "tape: {}", kv_kind(&e)).unwrap();
            return;
        }
        let calendar = &mut self.calendar;
        let day = calendar.@@cr_parse_date(«today»).and_then(|date| calendar.@@cr_day_number(«date»));
        match day {
            Ok(day) => self.now = day * 1000,
            Err(e) => {
                writeln!(self.out, "today: {}", cr_kind(&e)).unwrap();
                return;
            }
        }
        for f in rows {
            let text = if f[0] == "machine" { self.machine(f) } else { self.retire(f[1]) };
            let text = text.unwrap_or_else(|kind| kind.to_string());
            writeln!(self.out, "{}: {text}", f[1]).unwrap();
        }
        let records = self.tapes.@@records(«&tape»).unwrap();
        if records > 2 * self.tapes.@@size(«&tape»).unwrap() {
            let dropped = self.tapes.@@compact(«&tape»).unwrap();
            writeln!(self.out, "compacted {dropped}").unwrap();
        }
        let n = &self.counts;
        writeln!(
            self.out,
            "checked {} due {} booked {} adopted {} serviced {} retired {}",
            n.checked, n.due, n.booked, n.adopted, n.serviced, n.retired
        )
        .unwrap();
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let rows: Vec<Vec<&str>> =
        input.lines().map(|l| l.split_whitespace().collect::<Vec<_>>()).filter(|f| !f.is_empty()).collect();
    let mut fleet = Fleet {
        meters: quant::connect(),
        calendar: cronicle::connect(),
        tapes: kvtape::connect(),
        tape: rows[0][1].to_string(),
        now: 0,
        held: HashMap::new(),
        counts: Counts::default(),
        out: String::new(),
    };
    fleet.run(rows[1][1], &rows[2..]);
    io::stdout().write_all(fleet.out.as_bytes()).unwrap();
}
