mod docweave;
mod liftlog;
mod parcelpost;

use docweave::{Builder, Error as DwError};
use liftlog::{Athlete, Error as LlError, Page, Record};
use parcelpost::Error as PpError;
use std::collections::HashMap;
use std::io::{self, Read, Write};

const PAGE: i64 = 50;
const BATCH: usize = 50;
const TRIES: usize = 3;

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

fn pp_kind(e: &PpError) -> &'static str {
    match e {
        PpError::Invalid(_) => "invalid",
        PpError::NotFound(_) => "not_found",
        PpError::Conflict(_) => "conflict",
        PpError::Denied(_) => "denied",
        PpError::BadAddress(_) => "bad_address",
        PpError::Unavailable(_) => "unavailable",
        PpError::Expired(_) => "expired",
        PpError::Insufficient(_) => "insufficient",
        PpError::Retryable(_) => "retryable",
        PpError::Illegal(_) => "illegal",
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

/// Why a medal was given up: a parcelpost failure, or a quote over the budget.
enum Unshipped {
    Post(PpError),
    Dear,
}

impl From<PpError> for Unshipped {
    fn from(e: PpError) -> Self {
        Unshipped::Post(e)
    }
}

/// Adds the certificate's nodes to a builder.
fn fill(b: &mut Builder, handle: &str, place: i64, grams: i64) -> Result<(), DwError> {
    b.@@dw_attr(«"who", handle»)?;
    b.@@dw_attr(«"place", &place.to_string()»)?;
    b.@@dw_attr(«"grams", &grams.to_string()»)?;
    b.@@dw_open_section(«&format!("Place {place}")»)?;
    b.@@dw_para(«&format!("{handle} lifted {grams} g")»)?;
    b.@@dw_close_section()?;
    Ok(())
}

struct Awards {
    site: liftlog::Client,
    docs: docweave::Client,
    post: parcelpost::Client,
    s: Session,
    addresses: HashMap<String, String>,
    club: String,
    lift: String,
    since: i64,
    prefix: String,
    account: String,
    origin: String,
    carrier: String,
    service: String,
    medal: Vec<i64>,
    budget: i64,
    places: usize,
    me: i64,
    exercise: i64,
    shipped: i64,
    postage: i64,
    noted: i64,
}

fn number(text: &str) -> i64 {
    text.parse().unwrap_or(0)
}

impl Awards {
    fn new(cfg: &HashMap<String, Vec<String>>, addresses: HashMap<String, String>) -> Awards {
        let get = |k: &str, i: usize| cfg[k][i].clone();
        Awards {
            site: liftlog::connect(),
            docs: docweave::connect(),
            post: parcelpost::connect(),
            s: Session { handle: get("coach", 0), password: get("coach", 1), token: String::new() },
            addresses,
            club: get("club", 0),
            lift: get("lift", 0),
            since: number(&get("since", 0)),
            prefix: get("prefix", 0),
            account: get("post", 0),
            origin: get("post", 1),
            carrier: get("post", 2),
            service: get("post", 3),
            medal: cfg["medal"].iter().map(|x| number(x)).collect(),
            budget: number(&get("budget", 0)),
            places: usize::try_from(number(&get("winners", 0))).unwrap_or(0),
            me: 0,
            exercise: 0,
            shipped: 0,
            postage: 0,
            noted: 0,
        }
    }

    /// Logs in and finds the club, the lift and the contenders: the
    /// contenders, or the line to print when one of them fails.
    fn setup(&mut self) -> Result<Vec<Athlete>, String> {
        let site = &mut self.site;
        let s = &mut self.s;
        s.token = site.@@ll_login(«&s.handle, &s.password»).map_err(|e| format!("coach: {}", ll_kind(&e)))?;
        self.me = s.call(site, |c, t| c.@@ll_whoami(«t»)).unwrap();
        let club_name = self.club.clone();
        let club = s.call(site, |c, t| c.@@ll_club_find(«t, &club_name»)).map_err(|e| format!("club: {}", ll_kind(&e)))?;
        let lift = self.lift.clone();
        let exercise = s.call(site, |c, t| c.@@ll_exercise_find(«t, &lift»)).map_err(|e| format!("lift: {}", ll_kind(&e)))?;
        self.exercise = exercise.id;
        let members = s.every(site, |c, t, cursor| c.@@ll_club_members(«t, club.id, cursor, PAGE»)).unwrap();
        let me = self.me;
        let ids: Vec<i64> = members.iter().map(|m| m.athlete).filter(|&id| id != me).collect();
        let mut contenders = Vec::new();
        for chunk in ids.chunks(BATCH) {
            contenders.extend(s.call(site, |c, t| c.@@ll_athletes_get_many(«t, chunk»)).unwrap());
        }
        Ok(contenders)
    }

    /// The ranked contenders, best first, and how many were hidden.
    fn ranking(&mut self, contenders: Vec<Athlete>) -> (Vec<(Athlete, Record)>, usize) {
        let (site, s, since) = (&mut self.site, &mut self.s, self.since);
        let mut ranked = Vec::new();
        let mut hidden = 0;
        for a in contenders {
            let id = a.id;
            match s.every(site, |c, t, cursor| c.@@ll_records_since(«t, id, since, cursor, PAGE»)) {
                Err(LlError::Denied(_)) => hidden += 1,
                r => {
                    for record in r.unwrap() {
                        if record.exercise == self.exercise {
                            ranked.push((a.clone(), record));
                        }
                    }
                }
            }
        }
        ranked.sort_by(|(a, x), (b, y)| y.grams.cmp(&x.grams).then(x.day.cmp(&y.day)).then(a.id.cmp(&b.id)));
        (ranked, hidden)
    }

    /// Builds and commits the certificate; returns the failure that ends it.
    fn certificate(&mut self, doc: &str, handle: &str, place: i64, grams: i64) -> Result<(), DwError> {
        let mut build = 1;
        loop {
            let mut b = self.docs.@@dw_begin(«doc»)?;
            if let Err(e) = fill(&mut b, handle, place, grams) {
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
                    Ok(_) => return Ok(()),
                    Err(DwError::Busy(_)) if attempt < TRIES => attempt += 1,
                    Err(e) => {
                        b.@@dw_abandon().unwrap();
                        return Err(e);
                    }
                }
            }
        }
    }

    /// Quotes and buys the parcel's label; returns it with its price.
    fn buy(&mut self, parcel: &str) -> Result<(String, i64), Unshipped> {
        let post = &mut self.post;
        let mut quote = post.@@pp_get_quote(«parcel, &self.carrier, &self.service»)?;
        let price = post.@@pp_quote_price(«&quote»)?;
        if price > self.budget {
            return Err(Unshipped::Dear);
        }
        let mut failed = 0;
        loop {
            match post.@@pp_buy_label(«&quote») {
                Ok(label) => return Ok((label, price)),
                Err(PpError::Retryable(m)) => {
                    failed += 1;
                    if failed == TRIES {
                        return Err(PpError::Retryable(m).into());
                    }
                }
                Err(PpError::Expired(_)) => quote = post.@@pp_get_quote(«parcel, &self.carrier, &self.service»)?,
                Err(e) => return Err(e.into()),
            }
        }
    }

    fn tracking(&mut self, label: &str) -> String {
        self.post.@@pp_label_tracking(«label»).unwrap()
    }

    fn journal(&mut self, doc: &str, root: i64, key: &str, value: &str) {
        self.docs.@@dw_set_attr(«doc, root, key, value»).unwrap();
    }

    /// The medal's part of the winner's line.
    fn ship(&mut self, doc: &str, root: i64, notes: &HashMap<String, String>, handle: &str) -> String {
        if let Some(n) = notes.get("label") {
            return format!("sent {}", self.tracking(&format!("L{n}")));
        }
        let Some(to) = self.addresses.get(handle).cloned() else {
            return "noaddress".to_string();
        };
        let mut parcel = None;
        if let Some(n) = notes.get("parcel") {
            let p = format!("P{n}");
            let status = match self.post.@@pp_parcel_status(«&p») {
                Err(PpError::NotFound(_)) => "cancelled".to_string(),
                r => r.unwrap(),
            };
            if status == "created" {
                parcel = Some(p);
            } else if status != "cancelled" {
                // The label was bought, but the run stopped before journaling it.
                let label = self.post.@@pp_parcel_label(«&p»).unwrap();
                self.journal(doc, root, "label", &label[1..]);
                self.shipped += 1;
                return format!("shipped {}", self.tracking(&label));
            }
        }
        let parcel = match parcel {
            Some(p) => p,
            None => {
                let m = &self.medal;
                match self.post.@@pp_create_parcel(«&self.account, m[0], m[1], m[2], m[3]») {
                    Ok(p) => {
                        self.journal(doc, root, "parcel", &p[1..]);
                        p
                    }
                    Err(e) => return format!("unshipped {}", pp_kind(&e)),
                }
            }
        };
        let bought = self
            .post
            .@@pp_set_route(«&parcel, &self.origin, &to»)
            .map_err(Unshipped::from)
            .and_then(|()| self.buy(&parcel));
        match bought {
            Ok((label, price)) => {
                self.journal(doc, root, "label", &label[1..]);
                self.shipped += 1;
                self.postage += price;
                format!("shipped {}", self.tracking(&label))
            }
            Err(why) => {
                self.post.@@pp_cancel_parcel(«&parcel»).unwrap();
                self.docs.@@dw_del_attr(«doc, root, "parcel"»).unwrap();
                match why {
                    Unshipped::Post(e) => format!("unshipped {}", pp_kind(&e)),
                    Unshipped::Dear => "unshipped dear".to_string(),
                }
            }
        }
    }

    /// The id of a comment of yours with the text on the record, if any.
    fn posted(&mut self, record: i64, text: &str) -> Result<Option<i64>, LlError> {
        let comments =
            self.s.every(&mut self.site, |c, t, cursor| c.@@ll_comments_list(«t, "record", record, cursor, PAGE»))?;
        Ok(comments.iter().find(|c| c.author == self.me && c.text == text).map(|c| c.id))
    }

    /// Posts the comment unless it is there already; returns its id.
    fn note_once(&mut self, record: i64, text: &str) -> Result<i64, LlError> {
        if let Some(id) = self.posted(record, text)? {
            return Ok(id);
        }
        let mut posts = 0;
        loop {
            match self.s.call(&mut self.site, |c, t| c.@@ll_comment_post(«t, "record", record, text»)) {
                Err(LlError::Retryable(m)) => {
                    posts += 1;
                    // A lost answer may hide a comment that was posted after all.
                    if let Some(id) = self.posted(record, text)? {
                        return Ok(id);
                    }
                    if posts == TRIES {
                        return Err(LlError::Retryable(m));
                    }
                }
                r => return r,
            }
        }
    }

    /// The comment's part of the winner's line.
    fn comment(&mut self, doc: &str, root: i64, notes: &HashMap<String, String>, record: i64, text: &str) -> String {
        if let Some(id) = notes.get("comment") {
            return format!("comment {id}");
        }
        match self.note_once(record, text) {
            Ok(id) => {
                self.journal(doc, root, "comment", &id.to_string());
                self.noted += 1;
                format!("comment {id}")
            }
            Err(e) => format!("uncommented {}", ll_kind(&e)),
        }
    }

    fn winner(&mut self, place: i64, a: &Athlete, record: &Record) -> String {
        let doc = format!("{}{}", self.prefix, a.id);
        let head = format!("{}: place {place} {} g doc {doc}", a.handle, record.grams);
        let made = match self.docs.@@dw_exists(«&doc») {
            Ok(true) => Ok("kept"),
            Ok(false) => self.certificate(&doc, &a.handle, place, record.grams).map(|()| "made"),
            Err(e) => Err(e),
        };
        let made = match made {
            Ok(m) => m,
            Err(e) => return format!("{head} {}", dw_kind(&e)),
        };
        let root = self.docs.@@dw_root(«&doc»).unwrap();
        let notes: HashMap<String, String> = self.docs.@@dw_attrs(«&doc, root»).unwrap().into_iter().collect();
        if notes.get("who") != Some(&a.handle) {
            return format!("{head} taken");
        }
        let sent = self.ship(&doc, root, &notes, &a.handle);
        let text = format!("Place {place} in {}: {} g", self.lift, record.grams);
        let note = self.comment(&doc, root, &notes, record.id, &text);
        format!("{head} {made} {sent} {note}")
    }

    fn run(&mut self) -> Vec<String> {
        let contenders = match self.setup() {
            Ok(c) => c,
            Err(line) => return vec![line],
        };
        let (ranked, hidden) = self.ranking(contenders);
        let mut out = vec![format!("ranked {} hidden {hidden}", ranked.len())];
        let winners = &ranked[..ranked.len().min(self.places)];
        for (place, (a, record)) in (1..).zip(winners) {
            out.push(self.winner(place, a, record));
        }
        let balance = match self.post.@@pp_balance(«&self.account») {
            Ok(b) => b.to_string(),
            Err(e) => pp_kind(&e).to_string(),
        };
        out.push(format!(
            "awarded {} shipped {} postage {} noted {} balance {balance}",
            winners.len(),
            self.shipped,
            self.postage,
            self.noted
        ));
        out
    }
}

fn main() {
    let mut text = String::new();
    io::stdin().read_to_string(&mut text).unwrap();
    let mut cfg = HashMap::new();
    let mut addresses = HashMap::new();
    for line in text.lines() {
        let f: Vec<String> = line.split_whitespace().map(String::from).collect();
        if f.is_empty() {
            continue;
        }
        if f[0] == "address" {
            addresses.entry(f[1].clone()).or_insert_with(|| f[2].clone());
        } else {
            cfg.insert(f[0].clone(), f[1..].to_vec());
        }
    }
    let out = Awards::new(&cfg, addresses).run();
    let mut stdout = io::stdout().lock();
    for line in out {
        writeln!(stdout, "{line}").unwrap();
    }
}
