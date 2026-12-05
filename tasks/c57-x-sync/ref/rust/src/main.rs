mod ledger;
mod liftlog;

use ledger::Error as LgError;
use liftlog::{Error as LlError, Page, Workout};
use std::collections::{HashMap, HashSet};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const TAG: &str = "booked";
const POOL: &str = "pool";
const TRIES: usize = 3;
const BATCH: usize = 20;
const PAGE: i64 = 50;

fn kind(e: &LgError) -> &'static str {
    match e {
        LgError::Invalid(_) => "invalid",
        LgError::NotFound(_) => "not_found",
        LgError::Conflict(_) => "conflict",
        LgError::Unbalanced(_) => "unbalanced",
        LgError::Closed(_) => "closed",
        LgError::Retryable(_) => "retryable",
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

    /// Every workout of a paged list; read gets one page from a token and a cursor.
    fn every(
        &mut self,
        site: &mut liftlog::Client,
        mut read: impl FnMut(&mut liftlog::Client, &str, &str) -> Result<Page<Workout>, LlError>,
    ) -> Result<Vec<Workout>, LlError> {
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

/// Posts the draft: the sequence number and the posts made, or None if no
/// post committed.
fn post(books: &mut ledger::Client, draft: i64, key: &str, date: i64) -> Result<Option<(i64, usize)>, LgError> {
    for n in 1..=TRIES {
        match books.@@lg_post(«draft, key, date») {
            Ok(seq) => return Ok(Some((seq, n))),
            Err(LgError::Retryable(_)) => {}
            Err(e) => return Err(e),
        }
    }
    // A retryable failure may hide a commit, and only the key can tell.
    match books.@@lg_entry_by_key(«key») {
        Ok(seq) => Ok(Some((seq, TRIES))),
        Err(LgError::NotFound(_)) => Ok(None),
        Err(e) => panic!("{e}"),
    }
}

struct Sync {
    site: liftlog::Client,
    books: ledger::Client,
    date: i64,
    posted: i64,
    found: i64,
    total: i64,
    out: String,
}

impl Sync {
    fn post_load(&mut self, s: &mut Session, account: &str, w: &Workout, load: i64) -> String {
        let key = format!("train:{}:{}", s.handle, w.key);
        let books = &mut self.books;
        let draft = books.@@lg_new_draft(«&format!("w{}", w.id)»).unwrap();
        let done = books
            .@@lg_draft_add(«draft, account, load»)
            .and_then(|()| books.@@lg_draft_add(«draft, POOL, -load»))
            .and_then(|()| post(books, draft, &key, self.date));
        let (seq, n) = match done {
            Ok(Some(posted)) => posted,
            Ok(None) => {
                books.@@lg_draft_discard(«draft»).unwrap();
                return "gave up".to_string();
            }
            Err(e) => {
                books.@@lg_draft_discard(«draft»).unwrap();
                return kind(&e).to_string();
            }
        };
        s.call(&mut self.site, |c, t| c.@@ll_workout_tag(«t, w.id, TAG»)).unwrap();
        self.posted += 1;
        self.total += load;
        format!("posted {seq} tries {n}")
    }

    fn athlete(&mut self, handle: &str, password: &str, first: i64, last: i64) {
        let token = match self.site.@@ll_login(«handle, password») {
            Ok(token) => token,
            Err(LlError::Denied(_)) => {
                writeln!(self.out, "{handle}: login denied").unwrap();
                return;
            }
            Err(e) => panic!("{e}"),
        };
        let mut s = Session { handle: handle.to_string(), password: password.to_string(), token };
        let account = format!("load:{handle}");
        let opened = match self.books.@@lg_account_exists(«&account») {
            Ok(true) => Ok(false),
            Ok(false) => self.books.@@lg_open_account(«&account, "expense", "KGR"»).map(|()| true),
            Err(e) => Err(e),
        };
        match opened {
            Ok(true) => writeln!(self.out, "{handle}: opened {account}").unwrap(),
            Ok(false) => {}
            Err(e) => {
                writeln!(self.out, "{handle}: {}", kind(&e)).unwrap();
                return;
            }
        }
        let site = &mut self.site;
        let me = s.call(site, |c, t| c.@@ll_whoami(«t»)).unwrap();
        let listed = match s.every(site, |c, t, cursor| c.@@ll_workouts_list(«t, me, first, last, cursor, PAGE»)) {
            Ok(listed) => listed,
            Err(LlError::Invalid(_)) => {
                writeln!(self.out, "{handle}: invalid").unwrap();
                return;
            }
            Err(e) => panic!("{e}"),
        };
        let workouts: Vec<Workout> = listed.into_iter().filter(|w| !w.key.is_empty()).collect();
        if workouts.is_empty() {
            return;
        }
        let booked: HashSet<i64> = s
            .every(site, |c, t, cursor| c.@@ll_workouts_tagged(«t, me, TAG, cursor, PAGE»))
            .unwrap()
            .iter()
            .map(|w| w.id)
            .collect();
        let mut result: HashMap<i64, String> = HashMap::new();
        let mut todo = Vec::new();
        for w in &workouts {
            if booked.contains(&w.id) {
                result.insert(w.id, "booked".to_string());
                continue;
            }
            match self.books.@@lg_entry_by_key(«&format!("train:{handle}:{}", w.key)») {
                Ok(seq) => {
                    s.call(&mut self.site, |c, t| c.@@ll_workout_tag(«t, w.id, TAG»)).unwrap();
                    result.insert(w.id, format!("found {seq}"));
                    self.found += 1;
                }
                Err(LgError::Invalid(_)) => {
                    result.insert(w.id, "invalid".to_string());
                }
                Err(LgError::NotFound(_)) => todo.push(w),
                Err(e) => panic!("{e}"),
            }
        }
        let mut volume: HashMap<i64, i64> = todo.iter().map(|w| (w.id, 0)).collect();
        let ids: Vec<i64> = todo.iter().filter(|w| w.sets > 0).map(|w| w.id).collect();
        for chunk in ids.chunks(BATCH) {
            for st in s.call(&mut self.site, |c, t| c.@@ll_sets_for_workouts(«t, chunk»)).unwrap() {
                *volume.entry(st.workout).or_insert(0) += st.grams * st.reps;
            }
        }
        for w in todo {
            let load = volume[&w.id] / 1000;
            let r = if load > 0 { self.post_load(&mut s, &account, w, load) } else { "no load".to_string() };
            result.insert(w.id, r);
        }
        for w in &workouts {
            writeln!(self.out, "{handle} {}: {}", w.key, result[&w.id]).unwrap();
        }
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let lines: Vec<Vec<&str>> =
        input.lines().map(|l| l.split_whitespace().collect::<Vec<_>>()).filter(|f| !f.is_empty()).collect();
    let date = lines[0][1].parse().unwrap();
    let mut y = Sync {
        site: liftlog::connect(),
        books: ledger::connect(),
        date,
        posted: 0,
        found: 0,
        total: 0,
        out: String::new(),
    };
    for f in &lines[1..] {
        y.athlete(f[1], f[2], f[3].parse().unwrap(), f[4].parse().unwrap());
    }
    writeln!(y.out, "posted {} found {} load {}", y.posted, y.found, y.total).unwrap();
    io::stdout().write_all(y.out.as_bytes()).unwrap();
}
