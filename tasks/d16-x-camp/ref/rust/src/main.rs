mod cronicle;
mod ledger;
mod liftlog;

use cronicle::Error as CrError;
use ledger::Error as LgError;
use liftlog::{Athlete, Error as LlError, Page};
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const PAGE: i64 = 50;
const BATCH: usize = 50;
const BOOKINGS: i64 = 20;
const TRIES: usize = 3;
const INCOME: &str = "income:camp";

fn lg_kind(e: &LgError) -> &'static str {
    match e {
        LgError::Invalid(_) => "invalid",
        LgError::NotFound(_) => "not_found",
        LgError::Conflict(_) => "conflict",
        LgError::Unbalanced(_) => "unbalanced",
        LgError::Closed(_) => "closed",
        LgError::Retryable(_) => "retryable",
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

fn ll_kind(e: &LlError) -> &'static str {
    match e {
        LlError::Invalid(_) => "invalid",
        LlError::NotFound(_) => "not_found",
        LlError::Conflict(_) => "conflict",
        LlError::Denied(_) => "denied",
        LlError::Unauthorized(_) => "unauthorized",
        LlError::Expired(_) => "expired",
        LlError::RateLimited(_) => "rate_limited",
        LlError::Retryable(_) => "retryable",
        LlError::Failed(_) => "failed",
    }
}

/// Makes liftlog calls with a token, riding out the rate limit and expired tokens.
struct Session {
    handle: String,
    password: String,
    token: String,
}

impl Session {
    fn relogin(&mut self, site: &mut liftlog::Client) -> Result<(), LlError> {
        self.token = site.@@ll_login(«&self.handle, &self.password»)?;
        Ok(())
    }

    /// Waits out the rate limit's window. Neither call here is metered.
    fn pause(&mut self, site: &mut liftlog::Client) -> Result<(), LlError> {
        let ticks = loop {
            match site.@@ll_retry_after(«&self.token») {
                Err(LlError::Expired(_)) => self.relogin(site)?,
                r => break r?,
            }
        };
        if ticks == 0 {
            return Ok(());
        }
        loop {
            match site.@@ll_wait(«&self.token, ticks») {
                Err(LlError::Expired(_)) => self.relogin(site)?,
                r => return r,
            }
        }
    }

    fn call<T>(
        &mut self,
        site: &mut liftlog::Client,
        mut f: impl FnMut(&mut liftlog::Client, &str) -> Result<T, LlError>,
    ) -> Result<T, LlError> {
        loop {
            match f(site, &self.token) {
                Err(LlError::RateLimited(_)) => self.pause(site)?,
                Err(LlError::Expired(_)) => self.relogin(site)?,
                r => return r,
            }
        }
    }

    /// Every item of a paged list; read gets one page from a token and a cursor.
    fn every<T>(
        &mut self,
        site: &mut liftlog::Client,
        mut read: impl FnMut(&mut liftlog::Client, &str, &str) -> Result<Page<T>, LlError>,
    ) -> Result<Vec<T>, LlError> {
        let mut items = Vec::new();
        let mut cursor = String::new();
        loop {
            let (page, next) = self.call(site, |c, t| read(c, t, &cursor))?;
            items.extend(page);
            if next.is_empty() {
                return Ok(items);
            }
            cursor = next;
        }
    }
}

struct Track {
    resource: String,
    sessions: i64,
    fee: i64,
    /// The camp's bookings on the resource as (id, start, who), once read.
    held: Option<Result<Vec<(i64, i64, String)>, &'static str>>,
}

struct Camp {
    site: liftlog::Client,
    cal: cronicle::Client,
    books: ledger::Client,
    s: Session,
    cfg: HashMap<String, Vec<String>>,
    name: String,
    currency: String,
    date: i64,
    days: i64,
    length: i64,
    threshold: i64,
    exercise: i64,
    first: i64,
    tracks: HashMap<&'static str, Track>,
    billed: i64,
    booked: i64,
    total: i64,
}

fn number(text: &str) -> i64 {
    text.parse().unwrap_or(0)
}

impl Camp {
    fn new(cfg: HashMap<String, Vec<String>>) -> Camp {
        let get = |k: &str, i: usize| cfg[k][i].clone();
        let mut tracks = HashMap::new();
        for level in ["heavy", "light"] {
            tracks.insert(
                level,
                Track {
                    resource: get(level, 0),
                    sessions: number(&get(level, 1)),
                    fee: number(&get(level, 2)),
                    held: None,
                },
            );
        }
        Camp {
            site: liftlog::connect(),
            cal: cronicle::connect(),
            books: ledger::connect(),
            s: Session { handle: get("coach", 0), password: get("coach", 1), token: String::new() },
            name: get("camp", 0),
            date: number(&get("camp", 1)),
            currency: get("camp", 2),
            days: number(&get("days", 0)),
            length: number(&get("length", 0)),
            threshold: number(&get("cutoff", 1)),
            exercise: 0,
            first: 0,
            tracks,
            billed: 0,
            booked: 0,
            total: 0,
            cfg,
        }
    }

    /// Logs in and resolves the club, the lift and the first day: the
    /// attendees, or the line to print when one of them fails.
    fn setup(&mut self) -> Result<Vec<Athlete>, String> {
        let site = &mut self.site;
        let s = &mut self.s;
        s.token = site.@@ll_login(«&s.handle, &s.password»).map_err(|e| format!("coach: {}", ll_kind(&e)))?;
        let me = s.call(site, |c, t| c.@@ll_whoami(«t»)).unwrap();
        let club_name = self.cfg["club"][0].clone();
        let club = s.call(site, |c, t| c.@@ll_club_find(«t, &club_name»)).map_err(|e| format!("club: {}", ll_kind(&e)))?;
        let lift = self.cfg["cutoff"][0].clone();
        let exercise = s.call(site, |c, t| c.@@ll_exercise_find(«t, &lift»)).map_err(|e| format!("lift: {}", ll_kind(&e)))?;
        self.exercise = exercise.id;
        let start = self.cfg["start"][0].clone();
        self.first = self
            .cal
            .@@cr_parse_date(«&start»)
            .and_then(|d| self.cal.@@cr_day_number(«d»))
            .map_err(|e| format!("start: {}", cr_kind(&e)))?;
        let members = s.every(site, |c, t, cursor| c.@@ll_club_members(«t, club.id, cursor, PAGE»)).unwrap();
        let ids: Vec<i64> = members.iter().map(|m| m.athlete).filter(|&id| id != me).collect();
        let mut attendees = Vec::new();
        for chunk in ids.chunks(BATCH) {
            attendees.extend(s.call(site, |c, t| c.@@ll_athletes_get_many(«t, chunk»)).unwrap());
        }
        Ok(attendees)
    }

    /// Reads every camp booking on the track's resource, once per run.
    fn read_held(&mut self, level: &str) {
        let (first, days) = (self.first, self.days);
        let cal = &mut self.cal;
        let t = self.tracks.get_mut(level).unwrap();
        if t.held.is_some() {
            return;
        }
        let mut since = first * 1000;
        let till = (first + days) * 1000;
        let mut all = Vec::new();
        let got = loop {
            match cal.@@cr_bookings(«&t.resource, since, till, BOOKINGS») {
                Err(e) => break Err(cr_kind(&e)),
                Ok(page) => {
                    let full = page.len() as i64 == BOOKINGS;
                    if let Some(last) = page.last() {
                        since = last.start + 1;
                    }
                    all.extend(page.into_iter().map(|b| (b.id, b.start, b.who)));
                    if !full {
                        break Ok(all);
                    }
                }
            }
        };
        t.held = Some(got);
    }

    /// Books the next session at or after since: its id and start, or the
    /// kind of the failure.
    fn book_one(&mut self, resource: &str, handle: &str, since: i64) -> Result<(i64, i64), &'static str> {
        let start = match self.cal.@@cr_first_fit(«resource, since, self.length») {
            Ok(start) => start,
            Err(CrError::NotFound(_)) => return Err("full"),
            Err(e) => return Err(cr_kind(&e)),
        };
        if start / 1000 >= self.first + self.days {
            return Err("full");
        }
        let stop = start + self.length;
        let mut refused = 0;
        loop {
            match self.cal.@@cr_book(«resource, start, stop, handle») {
                Ok(id) => return Ok((id, start)),
                Err(CrError::Refused(_)) => {
                    refused += 1;
                    if refused == TRIES {
                        return Err("refused");
                    }
                }
                Err(e) => return Err(cr_kind(&e)),
            }
        }
    }

    /// Books sessions until the athlete holds the track's count.
    fn book(&mut self, resource: &str, sessions: i64, handle: &str, mine: &mut Vec<(i64, i64)>) -> Result<(), &'static str> {
        let mut since = match mine.last() {
            Some(&(_, start)) => (start / 1000 + 1) * 1000,
            None => self.first * 1000,
        };
        while (mine.len() as i64) < sessions {
            let got = self.book_one(resource, handle, since)?;
            mine.push(got);
            since = (got.1 / 1000 + 1) * 1000;
        }
        Ok(())
    }

    fn release(&mut self, mine: &[(i64, i64)]) {
        for &(id, _) in mine {
            self.cal.@@cr_cancel(«id»).unwrap();
        }
    }

    /// Posts the draft: the entry's sequence number, or None if no post committed.
    fn post(&mut self, draft: i64, key: &str) -> Result<Option<i64>, LgError> {
        for _ in 0..TRIES {
            match self.books.@@lg_post(«draft, key, self.date») {
                Err(LgError::Retryable(_)) => {}
                r => return r.map(Some),
            }
        }
        // A retryable failure may hide a commit, and only the key can tell.
        match self.books.@@lg_entry_by_key(«key») {
            Ok(seq) => Ok(Some(seq)),
            Err(LgError::NotFound(_)) => Ok(None),
            Err(e) => panic!("{e}"),
        }
    }

    /// The entry's sequence number, or the kind of the failure.
    fn bill(&mut self, account: &str, key: &str, amount: i64) -> Result<i64, &'static str> {
        let draft = self.books.@@lg_new_draft(«"camp"»).unwrap();
        let posted = self
            .books
            .@@lg_draft_add(«draft, account, amount»)
            .and_then(|()| self.books.@@lg_draft_add(«draft, INCOME, -amount»))
            .and_then(|()| self.post(draft, key));
        let why = match posted {
            Ok(Some(seq)) => return Ok(seq),
            Ok(None) => "retryable",
            Err(e) => lg_kind(&e),
        };
        self.books.@@lg_draft_discard(«draft»).unwrap();
        Err(why)
    }

    fn athlete(&mut self, a: &Athlete) -> String {
        let key = format!("camp:{}:{}", self.name, a.handle);
        match self.books.@@lg_entry_by_key(«&key») {
            Ok(seq) => return format!("billed {seq}"),
            Err(LgError::NotFound(_)) => {}
            Err(e) => return lg_kind(&e).to_string(),
        }
        let exercise = self.exercise;
        let level = match self.s.call(&mut self.site, |c, t| c.@@ll_record_find(«t, a.id, exercise»)) {
            Ok(r) if r.grams >= self.threshold => "heavy",
            Ok(_) | Err(LlError::NotFound(_)) => "light",
            Err(LlError::Denied(_)) => return "hidden".to_string(),
            Err(e) => panic!("{e}"),
        };
        let account = format!("receivable:{}", a.handle);
        let opened = match self.books.@@lg_account_exists(«&account») {
            Ok(false) => self.books.@@lg_open_account(«&account, "asset", &self.currency»),
            r => r.map(|_| ()),
        };
        if let Err(e) = opened {
            return lg_kind(&e).to_string();
        }
        self.read_held(level);
        let t = &self.tracks[level];
        let (resource, sessions, fee) = (t.resource.clone(), t.sessions, t.fee);
        let mut mine: Vec<(i64, i64)> = match t.held.as_ref().unwrap() {
            Err(why) => return format!("unbooked {why}"),
            Ok(held) => held.iter().filter(|b| b.2 == a.handle).map(|b| (b.0, b.1)).collect(),
        };
        let before = mine.len();
        if let Err(why) = self.book(&resource, sessions, &a.handle, &mut mine) {
            self.release(&mine);
            return format!("unbooked {why}");
        }
        let amount = sessions * fee;
        let seq = match self.bill(&account, &key, amount) {
            Ok(seq) => seq,
            Err(why) => {
                self.release(&mine);
                return format!("unbilled {why}");
            }
        };
        self.billed += 1;
        self.booked += (mine.len() - before) as i64;
        self.total += amount;
        let ids: Vec<String> = mine.iter().map(|b| b.0.to_string()).collect();
        format!("{level} billed {seq} sessions {}", ids.join(" "))
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut cfg = HashMap::new();
    for line in input.lines() {
        let f: Vec<String> = line.split_whitespace().map(String::from).collect();
        if let Some((head, rest)) = f.split_first() {
            cfg.insert(head.clone(), rest.to_vec());
        }
    }
    let mut camp = Camp::new(cfg);
    let mut out = String::new();
    match camp.setup() {
        Err(line) => writeln!(out, "{line}").unwrap(),
        Ok(attendees) => {
            for a in &attendees {
                let r = camp.athlete(a);
                writeln!(out, "{}: {r}", a.handle).unwrap();
            }
            writeln!(out, "camp {} billed {} sessions {} total {}", camp.name, camp.billed, camp.booked, camp.total)
                .unwrap();
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
