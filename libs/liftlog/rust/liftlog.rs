//! liftlog: the client for a workout-logging site. See liftlog.md.
#![allow(dead_code)]

use std::collections::{BTreeMap, BTreeSet, HashMap};
use std::fmt;
use std::fmt::Write as _;

const FIXTURE: &str = "liftlog_fixture.txt";
const STATE: &str = "liftlog_state.txt";
const MAX_DAY: i64 = 100_000;
const MAX_GRAMS: i64 = 1_000_000;
const MAX_REPS: i64 = 1000;
const MAX_WAIT: i64 = 10_000;
const PAGE_MAX: i64 = 50;
const BATCH_MAX: usize = 50;
const SET_BATCH_MAX: usize = 20;
const SETS_MAX: usize = 50;
const TAGS_MAX: usize = 8;
const TEXT_MAX: usize = 140;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Error {
    Invalid(String),
    NotFound(String),
    Conflict(String),
    Denied(String),
    Unauthorized(String),
    Expired(String),
    RateLimited(String),
    Retryable(String),
    Failed(String),
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Error::Invalid(m) => write!(f, "invalid: {m}"),
            Error::NotFound(m) => write!(f, "not_found: {m}"),
            Error::Conflict(m) => write!(f, "conflict: {m}"),
            Error::Denied(m) => write!(f, "denied: {m}"),
            Error::Unauthorized(m) => write!(f, "unauthorized: {m}"),
            Error::Expired(m) => write!(f, "expired: {m}"),
            Error::RateLimited(m) => write!(f, "rate_limited: {m}"),
            Error::Retryable(m) => write!(f, "retryable: {m}"),
            Error::Failed(m) => write!(f, "failed: {m}"),
        }
    }
}

impl std::error::Error for Error {}

/// One page of a list and the cursor of the next, empty after the last.
pub type Page<T> = (Vec<T>, String);

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Athlete {
    pub id: i64,
    pub handle: String,
    pub name: String,
    pub hidden: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Stats {
    pub workouts: i64,
    pub sets: i64,
    pub volume: i64,
    pub records: i64,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Exercise {
    pub id: i64,
    pub name: String,
    pub group: String,
}

/// A workout; `sets` counts its sets and `key` is empty when it has none.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Workout {
    pub id: i64,
    pub athlete: i64,
    pub day: i64,
    pub title: String,
    pub key: String,
    pub sets: i64,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Set {
    pub id: i64,
    pub workout: i64,
    pub exercise: i64,
    pub grams: i64,
    pub reps: i64,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Record {
    pub id: i64,
    pub athlete: i64,
    pub exercise: i64,
    pub grams: i64,
    pub reps: i64,
    pub day: i64,
    pub workout: i64,
}

/// A club; `members` counts them.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Club {
    pub id: i64,
    pub name: String,
    pub owner: i64,
    pub open: bool,
    pub members: i64,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Member {
    pub athlete: i64,
    pub role: String,
    pub since: i64,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Comment {
    pub id: i64,
    pub author: i64,
    pub kind: String,
    pub target: i64,
    pub day: i64,
    pub text: String,
}

/// An upload; `lines` counts the lines waiting to be committed.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Upload {
    pub id: i64,
    pub day: i64,
    pub title: String,
    pub key: String,
    pub state: String,
    pub workout: i64,
    pub lines: i64,
}

#[derive(Clone)]
struct AthleteRow {
    handle: String,
    password: String,
    name: String,
    hidden: bool,
}

#[derive(Clone)]
struct WorkoutRow {
    athlete: i64,
    day: i64,
    title: String,
    key: String,
}

#[derive(Clone)]
struct ClubRow {
    name: String,
    owner: i64,
    open: bool,
}

#[derive(Clone)]
struct MemberRow {
    club: i64,
    athlete: i64,
    role: String,
    since: i64,
}

#[derive(Clone)]
struct UploadRow {
    athlete: i64,
    day: i64,
    title: String,
    key: String,
    state: String,
    workout: i64,
    lines: Vec<(i64, i64, i64)>,
}

pub struct Client {
    athletes: BTreeMap<i64, AthleteRow>,
    exercises: BTreeMap<i64, Exercise>,
    workouts: BTreeMap<i64, WorkoutRow>,
    sets: BTreeMap<i64, Set>,
    records: BTreeMap<i64, Record>,
    clubs: BTreeMap<i64, ClubRow>,
    comments: BTreeMap<i64, Comment>,
    uploads: BTreeMap<i64, UploadRow>,
    tags: BTreeSet<(i64, String)>,
    members: Vec<MemberRow>,
    invites: BTreeSet<(i64, i64)>,
    follows: BTreeSet<(i64, i64)>,
    today: i64,
    limit: Option<(i64, i64)>,
    ttl: i64,
    faults: HashMap<String, String>,
    next_id: i64,
    sessions: HashMap<String, (i64, i64)>,
    logins: i64,
    clock: i64,
    window: i64,
    used: i64,
    tally: HashMap<String, i64>,
    save: Option<&'static str>,
    calls: u64,
}

fn invalid(m: &str) -> Error {
    Error::Invalid(m.to_string())
}

fn not_found(m: &str) -> Error {
    Error::NotFound(m.to_string())
}

fn conflict(m: &str) -> Error {
    Error::Conflict(m.to_string())
}

fn denied(m: &str) -> Error {
    Error::Denied(m.to_string())
}

fn check_slug(s: &str) -> Result<(), Error> {
    let ok = (1..=24).contains(&s.len()) && s.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_');
    if ok { Ok(()) } else { Err(Error::Invalid(format!("bad name {s:?}"))) }
}

fn check_word(s: &str) -> Result<(), Error> {
    let ok = (1..=32).contains(&s.len()) && s.bytes().all(|b| b.is_ascii_alphanumeric() || b"_.:-".contains(&b));
    if ok { Ok(()) } else { Err(Error::Invalid(format!("bad word {s:?}"))) }
}

fn check_text(s: &str) -> Result<(), Error> {
    let ok = (1..=TEXT_MAX).contains(&s.len())
        && s.bytes().all(|b| (b' '..=b'~').contains(&b))
        && !s.starts_with(' ')
        && !s.ends_with(' ');
    if ok { Ok(()) } else { Err(invalid("bad text")) }
}

fn check_range(v: i64, lo: i64, hi: i64, what: &str) -> Result<(), Error> {
    if (lo..=hi).contains(&v) { Ok(()) } else { Err(Error::Invalid(format!("bad {what} {v}"))) }
}

fn check_day(d: i64) -> Result<(), Error> {
    check_range(d, 0, MAX_DAY, "day")
}

fn check_load(grams: i64, reps: i64) -> Result<(), Error> {
    check_range(grams, 0, MAX_GRAMS, "grams")?;
    check_range(reps, 1, MAX_REPS, "reps")
}

fn check_kind(kind: &str) -> Result<(), Error> {
    if ["workout", "record", "club"].contains(&kind) { Ok(()) } else { Err(Error::Invalid(format!("bad kind {kind:?}"))) }
}

/// The offset a cursor stands for, after checking it and the page size.
fn cursor_offset(cursor: &str, limit: i64) -> Result<usize, Error> {
    check_range(limit, 1, PAGE_MAX, "limit")?;
    if cursor.is_empty() {
        return Ok(0);
    }
    let digits = cursor.strip_prefix('c').unwrap_or("");
    let ok = (1..=9).contains(&digits.len()) && !digits.starts_with('0') && digits.bytes().all(|b| b.is_ascii_digit());
    if !ok {
        return Err(Error::Invalid(format!("bad cursor {cursor:?}")));
    }
    Ok(digits.parse().unwrap_or(0))
}

fn slice<T: Clone>(items: Vec<T>, off: usize, limit: i64) -> Page<T> {
    let end = off + limit as usize;
    let next = if end < items.len() { format!("c{end}") } else { String::new() };
    (items.into_iter().skip(off).take(limit as usize).collect(), next)
}

fn id_list(ids: &[i64], most: usize) -> Result<Vec<i64>, Error> {
    if ids.is_empty() || ids.len() > most {
        return Err(invalid("bad id list"));
    }
    Ok(ids.iter().copied().collect::<BTreeSet<i64>>().into_iter().collect())
}

fn lookup<'a, T>(m: &'a BTreeMap<i64, T>, id: i64, what: &str) -> Result<&'a T, Error> {
    m.get(&id).ok_or_else(|| Error::NotFound(format!("no {what} {id}")))
}

fn atoi(s: &str) -> i64 {
    let digits = s.strip_prefix('-').unwrap_or(s);
    if digits.is_empty() || !digits.bytes().all(|b| b.is_ascii_digit()) {
        return 0;
    }
    s.parse().unwrap_or(0)
}

fn or_dash(s: &str) -> &str {
    if s.is_empty() { "-" } else { s }
}

fn no_dash(s: &str) -> String {
    if s == "-" { String::new() } else { s.to_string() }
}

fn view(id: i64, a: &AthleteRow) -> Athlete {
    Athlete { id, handle: a.handle.clone(), name: a.name.clone(), hidden: a.hidden }
}

fn upload_view(id: i64, u: &UploadRow) -> Upload {
    Upload {
        id,
        day: u.day,
        title: u.title.clone(),
        key: u.key.clone(),
        state: u.state.clone(),
        workout: u.workout,
        lines: u.lines.len() as i64,
    }
}

impl Client {
    fn new(text: &str, save: Option<&'static str>) -> Client {
        let mut c = Client {
            athletes: BTreeMap::new(),
            exercises: BTreeMap::new(),
            workouts: BTreeMap::new(),
            sets: BTreeMap::new(),
            records: BTreeMap::new(),
            clubs: BTreeMap::new(),
            comments: BTreeMap::new(),
            uploads: BTreeMap::new(),
            tags: BTreeSet::new(),
            members: Vec::new(),
            invites: BTreeSet::new(),
            follows: BTreeSet::new(),
            today: 0,
            limit: None,
            ttl: 0,
            faults: HashMap::new(),
            next_id: 0,
            sessions: HashMap::new(),
            logins: 0,
            clock: 0,
            window: -1,
            used: 0,
            tally: HashMap::new(),
            save,
            calls: 0,
        };
        let mut ids = 0;
        for line in text.split('\n') {
            let f: Vec<&str> = line.split(' ').collect();
            let n: Vec<i64> = f.iter().skip(1).map(|x| atoi(x)).chain(std::iter::repeat(0)).take(8).collect();
            match (f[0], f.len()) {
                ("athlete", 6..) => {
                    let row = AthleteRow { handle: f[2].into(), password: f[3].into(), name: f[4].into(), hidden: n[4] != 0 };
                    c.athletes.insert(n[0], row);
                }
                ("exercise", 4..) => {
                    c.exercises.insert(n[0], Exercise { id: n[0], name: f[2].into(), group: f[3].into() });
                }
                ("workout", 6..) => {
                    let row = WorkoutRow { athlete: n[1], day: n[2], title: f[4].into(), key: no_dash(f[5]) };
                    c.workouts.insert(n[0], row);
                }
                ("set", 6..) => {
                    c.sets.insert(n[0], Set { id: n[0], workout: n[1], exercise: n[2], grams: n[3], reps: n[4] });
                }
                ("tag", 3..) => {
                    c.tags.insert((n[0], f[2].to_string()));
                }
                ("record", 8..) => {
                    let r = Record { id: n[0], athlete: n[1], exercise: n[2], grams: n[3], reps: n[4], day: n[5], workout: n[6] };
                    c.records.insert(n[0], r);
                }
                ("club", 5..) => {
                    c.clubs.insert(n[0], ClubRow { name: f[2].into(), owner: n[2], open: n[3] != 0 });
                }
                ("member", 5..) => {
                    c.members.retain(|m| !(m.club == n[0] && m.athlete == n[1]));
                    c.members.push(MemberRow { club: n[0], athlete: n[1], role: f[3].into(), since: n[3] });
                }
                ("invite", 3..) => {
                    c.invites.insert((n[0], n[1]));
                }
                ("follow", 3..) => {
                    c.follows.insert((n[0], n[1]));
                }
                ("comment", 7..) => {
                    let text = f[6..].join(" ");
                    c.comments.insert(n[0], Comment { id: n[0], author: n[1], kind: f[3].into(), target: n[3], day: n[4], text });
                }
                ("upload", 8..) => {
                    let row = UploadRow {
                        athlete: n[1],
                        day: n[2],
                        title: f[4].into(),
                        key: no_dash(f[5]),
                        state: f[6].into(),
                        workout: n[6],
                        lines: Vec::new(),
                    };
                    c.uploads.insert(n[0], row);
                }
                ("line", 5..) => {
                    if let Some(u) = c.uploads.get_mut(&n[0]) {
                        u.lines.push((n[1], n[2], n[3]));
                    }
                }
                ("today", 2..) => c.today = n[0],
                ("limit", 3..) if n[0] > 0 && n[1] > 0 => c.limit = Some((n[0], n[1])),
                ("ttl", 2..) => c.ttl = n[0],
                ("fault", 4..) => {
                    c.faults.insert(format!("{} {}", f[1], n[1]), f[3].to_string());
                }
                ("ids", 2..) => ids = n[0],
                _ => {}
            }
        }
        let top = [
            c.athletes.keys().last(),
            c.exercises.keys().last(),
            c.workouts.keys().last(),
            c.sets.keys().last(),
            c.records.keys().last(),
            c.clubs.keys().last(),
            c.comments.keys().last(),
            c.uploads.keys().last(),
        ]
        .into_iter()
        .flatten()
        .copied()
        .max()
        .unwrap_or(0);
        c.next_id = ids.max(top + 1);
        c
    }

    fn dump(&self) -> String {
        let mut out = String::new();
        for (id, a) in &self.athletes {
            let _ = writeln!(out, "athlete {id} {} {} {} {}", a.handle, a.password, a.name, i64::from(a.hidden));
        }
        for e in self.exercises.values() {
            let _ = writeln!(out, "exercise {} {} {}", e.id, e.name, e.group);
        }
        for (id, w) in &self.workouts {
            let _ = writeln!(out, "workout {id} {} {} {} {}", w.athlete, w.day, w.title, or_dash(&w.key));
        }
        for s in self.sets.values() {
            let _ = writeln!(out, "set {} {} {} {} {}", s.id, s.workout, s.exercise, s.grams, s.reps);
        }
        for (w, t) in &self.tags {
            let _ = writeln!(out, "tag {w} {t}");
        }
        for r in self.records.values() {
            let _ = writeln!(out, "record {} {} {} {} {} {} {}", r.id, r.athlete, r.exercise, r.grams, r.reps, r.day, r.workout);
        }
        for (id, k) in &self.clubs {
            let _ = writeln!(out, "club {id} {} {} {}", k.name, k.owner, i64::from(k.open));
        }
        let mut members = self.members.clone();
        members.sort_by_key(|m| (m.club, m.athlete));
        for m in &members {
            let _ = writeln!(out, "member {} {} {} {}", m.club, m.athlete, m.role, m.since);
        }
        for (c, a) in &self.invites {
            let _ = writeln!(out, "invite {c} {a}");
        }
        for (a, b) in &self.follows {
            let _ = writeln!(out, "follow {a} {b}");
        }
        for k in self.comments.values() {
            let _ = writeln!(out, "comment {} {} {} {} {} {}", k.id, k.author, k.kind, k.target, k.day, k.text);
        }
        for (id, u) in &self.uploads {
            let _ = writeln!(out, "upload {id} {} {} {} {} {} {}", u.athlete, u.day, u.title, or_dash(&u.key), u.state, u.workout);
            for (e, g, r) in &u.lines {
                let _ = writeln!(out, "line {id} {e} {g} {r}");
            }
        }
        out
    }

    fn finish<T>(&mut self, r: Result<T, Error>) -> Result<T, Error> {
        if let Some(path) = self.save {
            let _ = std::fs::write(path, format!("{}calls {}\n", self.dump(), self.calls));
        }
        r
    }

    fn open_call<T>(&mut self, f: impl FnOnce(&mut Self) -> Result<T, Error>) -> Result<T, Error> {
        self.calls += 1;
        self.clock += 1;
        let r = f(self);
        self.finish(r)
    }

    /// Counts the call, ticks the clock, checks the session and, for a
    /// metered function, the rate limit, then runs f with the athlete id.
    fn call<T>(&mut self, token: &str, metered: bool, f: impl FnOnce(&mut Self, i64) -> Result<T, Error>) -> Result<T, Error> {
        self.calls += 1;
        self.clock += 1;
        let r = self.session(token).and_then(|me| {
            if metered {
                self.meter()?;
            }
            f(self, me)
        });
        self.finish(r)
    }

    fn session(&mut self, token: &str) -> Result<i64, Error> {
        let Some(s) = self.sessions.get_mut(token) else {
            return Err(Error::Unauthorized("no such session".into()));
        };
        if self.ttl > 0 && s.1 >= self.ttl {
            self.sessions.remove(token);
            return Err(Error::Expired("session expired".into()));
        }
        s.1 += 1;
        Ok(s.0)
    }

    fn meter(&mut self) -> Result<(), Error> {
        let Some((most, per)) = self.limit else {
            return Ok(());
        };
        let w = (self.clock - 1).div_euclid(per);
        if w != self.window {
            self.window = w;
            self.used = 0;
        }
        if self.used >= most {
            return Err(Error::RateLimited("rate limited".into()));
        }
        self.used += 1;
        Ok(())
    }

    fn fault(&mut self, op: &str) -> String {
        let n = self.tally.entry(op.to_string()).or_insert(0);
        *n += 1;
        self.faults.get(&format!("{op} {n}")).cloned().unwrap_or_default()
    }

    fn new_id(&mut self) -> i64 {
        self.next_id += 1;
        self.next_id - 1
    }

    fn athlete(&self, id: i64) -> Result<&AthleteRow, Error> {
        lookup(&self.athletes, id, "athlete")
    }

    fn workout(&self, id: i64) -> Result<&WorkoutRow, Error> {
        lookup(&self.workouts, id, "workout")
    }

    fn club(&self, id: i64) -> Result<&ClubRow, Error> {
        lookup(&self.clubs, id, "club")
    }

    fn exercise(&self, id: i64) -> Result<&Exercise, Error> {
        lookup(&self.exercises, id, "exercise")
    }

    fn can_see(&self, me: i64, athlete: i64) -> bool {
        athlete == me || !self.athletes[&athlete].hidden || self.follows.contains(&(athlete, me))
    }

    fn see(&self, me: i64, athlete: i64) -> Result<(), Error> {
        if self.can_see(me, athlete) { Ok(()) } else { Err(denied("hidden athlete")) }
    }

    fn own(me: i64, athlete: i64) -> Result<(), Error> {
        if athlete == me { Ok(()) } else { Err(denied("not yours")) }
    }

    fn member(&mut self, club: i64, athlete: i64) -> Option<&mut MemberRow> {
        self.members.iter_mut().find(|m| m.club == club && m.athlete == athlete)
    }

    fn role(&self, club: i64, athlete: i64) -> &str {
        self.members.iter().find(|m| m.club == club && m.athlete == athlete).map_or("", |m| m.role.as_str())
    }

    fn is_admin(&self, club: i64, athlete: i64) -> bool {
        matches!(self.role(club, athlete), "owner" | "admin")
    }

    /// The athlete whose visibility guards a comment target, or 0 for a club.
    fn target(&self, kind: &str, target: i64) -> Result<i64, Error> {
        match kind {
            "workout" => Ok(self.workout(target)?.athlete),
            "record" => Ok(lookup(&self.records, target, "record")?.athlete),
            _ => self.club(target).map(|_| 0),
        }
    }

    fn see_target(&self, me: i64, kind: &str, target: i64) -> Result<(), Error> {
        match self.target(kind, target)? {
            0 => Ok(()),
            owner => self.see(me, owner),
        }
    }

    fn sets_of(&self, w: i64) -> Vec<Set> {
        self.sets.values().filter(|s| s.workout == w).cloned().collect()
    }

    fn workout_views(&self, ids: &[i64]) -> Vec<Workout> {
        let mut counts: HashMap<i64, i64> = HashMap::new();
        for s in self.sets.values() {
            *counts.entry(s.workout).or_insert(0) += 1;
        }
        ids.iter()
            .map(|&id| {
                let w = &self.workouts[&id];
                let sets = counts.get(&id).copied().unwrap_or(0);
                Workout { id, athlete: w.athlete, day: w.day, title: w.title.clone(), key: w.key.clone(), sets }
            })
            .collect()
    }

    fn club_view(&self, id: i64) -> Club {
        let k = &self.clubs[&id];
        let members = self.members.iter().filter(|m| m.club == id).count() as i64;
        Club { id, name: k.name.clone(), owner: k.owner, open: k.open, members }
    }

    /// Raises the athlete's record for the exercise if the set beats it.
    fn bump(&mut self, athlete: i64, exercise: i64, grams: i64, reps: i64, day: i64, workout: i64) {
        if let Some(r) = self.records.values_mut().find(|r| r.athlete == athlete && r.exercise == exercise) {
            if grams > r.grams || (grams == r.grams && reps > r.reps) {
                (r.grams, r.reps, r.day, r.workout) = (grams, reps, day, workout);
            }
            return;
        }
        let id = self.new_id();
        self.records.insert(id, Record { id, athlete, exercise, grams, reps, day, workout });
    }

    fn add_set(&mut self, w: i64, exercise: i64, grams: i64, reps: i64) -> i64 {
        let id = self.new_id();
        self.sets.insert(id, Set { id, workout: w, exercise, grams, reps });
        let (athlete, day) = (self.workouts[&w].athlete, self.workouts[&w].day);
        self.bump(athlete, exercise, grams, reps, day, w);
        id
    }

    fn make_workout(&mut self, athlete: i64, day: i64, title: &str, key: &str) -> i64 {
        let id = self.new_id();
        self.workouts.insert(id, WorkoutRow { athlete, day, title: title.to_string(), key: key.to_string() });
        id
    }

    fn find_athlete(&self, handle: &str) -> Option<i64> {
        self.athletes.iter().find(|(_, a)| a.handle == handle).map(|(&id, _)| id)
    }

    fn club_id_by_name(&self, name: &str) -> Option<i64> {
        self.clubs.iter().find(|(_, k)| k.name == name).map(|(&id, _)| id)
    }

    fn upload(&self, me: i64, id: i64) -> Result<&UploadRow, Error> {
        let u = lookup(&self.uploads, id, "upload")?;
        Client::own(me, u.athlete)?;
        Ok(u)
    }

    fn drop_member(&mut self, club: i64, athlete: i64) {
        self.members.retain(|m| !(m.club == club && m.athlete == athlete));
    }

    fn record_page(&self, athlete: i64, from: i64, off: usize, limit: i64) -> Page<Record> {
        let mut rs: Vec<Record> = self.records.values().filter(|r| r.athlete == athlete && r.day >= from).cloned().collect();
        rs.sort_by_key(|r| r.exercise);
        slice(rs, off, limit)
    }

    fn follow_ids(&self, athlete: i64, followers: bool, cursor: &str, limit: i64) -> Result<Page<i64>, Error> {
        let off = cursor_offset(cursor, limit)?;
        self.athlete(athlete)?;
        let ids: Vec<i64> = if followers {
            self.follows.iter().filter(|p| p.1 == athlete).map(|p| p.0).collect::<BTreeSet<_>>().into_iter().collect()
        } else {
            self.follows.iter().filter(|p| p.0 == athlete).map(|p| p.1).collect()
        };
        Ok(slice(ids, off, limit))
    }

    // Sessions and the site.

    /// Creates an athlete and returns its id.
    pub fn @@ll_register(&mut self, «handle: &str, password: &str, name: &str») -> Result<i64, Error> {
        self.open_call(|c| {
            check_slug(handle)?;
            check_word(password)?;
            check_word(name)?;
            if c.find_athlete(handle).is_some() {
                return Err(Error::Conflict(format!("handle {handle} taken")));
            }
            let id = c.new_id();
            let row = AthleteRow { handle: handle.into(), password: password.into(), name: name.into(), hidden: false };
            c.athletes.insert(id, row);
            Ok(id)
        })
    }

    /// Starts a session and returns its token.
    pub fn @@ll_login(&mut self, «handle: &str, password: &str») -> Result<String, Error> {
        self.open_call(|c| {
            check_slug(handle)?;
            check_word(password)?;
            let id = c.find_athlete(handle).filter(|id| c.athletes[id].password == password);
            let id = id.ok_or_else(|| denied("bad credentials"))?;
            c.logins += 1;
            let token = format!("tok{}", c.logins);
            c.sessions.insert(token.clone(), (id, 0));
            Ok(token)
        })
    }

    /// Ends the session.
    pub fn @@ll_logout(&mut self, «token: &str») -> Result<(), Error> {
        self.call(token, false, |c, _| {
            c.sessions.remove(token);
            Ok(())
        })
    }

    /// Your athlete id.
    pub fn @@ll_whoami(&mut self, «token: &str») -> Result<i64, Error> {
        self.call(token, true, |_, me| Ok(me))
    }

    /// The site's current day.
    pub fn @@ll_today(&mut self, «token: &str») -> Result<i64, Error> {
        self.call(token, true, |c, _| Ok(c.today))
    }

    /// How many more metered calls the window allows, or -1 without a rate limit.
    pub fn @@ll_quota(&mut self, «token: &str») -> Result<i64, Error> {
        self.call(token, false, |c, _| {
            let Some((most, per)) = c.limit else {
                return Ok(-1);
            };
            if (c.clock - 1).div_euclid(per) != c.window {
                return Ok(most);
            }
            Ok(most - c.used)
        })
    }

    /// How many ticks to wait before a metered call can succeed.
    pub fn @@ll_retry_after(&mut self, «token: &str») -> Result<i64, Error> {
        self.call(token, false, |c, _| {
            let Some((most, per)) = c.limit else {
                return Ok(0);
            };
            let w = (c.clock - 1).div_euclid(per);
            if w != c.window || c.used < most {
                return Ok(0);
            }
            Ok((w + 1) * per - c.clock)
        })
    }

    /// Lets ticks pass.
    pub fn @@ll_wait(&mut self, «token: &str, ticks: i64») -> Result<(), Error> {
        self.call(token, false, |c, _| {
            check_range(ticks, 1, MAX_WAIT, "ticks")?;
            c.clock += ticks - 1;
            Ok(())
        })
    }

    // Athletes.

    pub fn @@ll_athlete_get(&mut self, «token: &str, athlete: i64») -> Result<Athlete, Error> {
        self.call(token, true, |c, _| Ok(view(athlete, c.athlete(athlete)?)))
    }

    pub fn @@ll_athlete_find(&mut self, «token: &str, handle: &str») -> Result<Athlete, Error> {
        self.call(token, true, |c, _| {
            check_slug(handle)?;
            let id = c.find_athlete(handle).ok_or_else(|| Error::NotFound(format!("no athlete {handle}")))?;
            Ok(view(id, &c.athletes[&id]))
        })
    }

    pub fn @@ll_athletes_get_many(&mut self, «token: &str, ids: &[i64]») -> Result<Vec<Athlete>, Error> {
        self.call(token, true, |c, _| id_list(ids, BATCH_MAX)?.into_iter().map(|id| Ok(view(id, c.athlete(id)?))).collect())
    }

    /// A page of athletes by id.
    pub fn @@ll_athletes_list(&mut self, «token: &str, cursor: &str, limit: i64») -> Result<Page<Athlete>, Error> {
        self.call(token, true, |c, _| {
            let off = cursor_offset(cursor, limit)?;
            Ok(slice(c.athletes.iter().map(|(&id, a)| view(id, a)).collect(), off, limit))
        })
    }

    /// A page of athletes whose handle starts with the prefix, by handle.
    pub fn @@ll_athletes_search(&mut self, «token: &str, prefix: &str, cursor: &str, limit: i64») -> Result<Page<Athlete>, Error> {
        self.call(token, true, |c, _| {
            let off = cursor_offset(cursor, limit)?;
            if !prefix.is_empty() {
                check_slug(prefix)?;
            }
            let mut out: Vec<Athlete> =
                c.athletes.iter().filter(|(_, a)| a.handle.starts_with(prefix)).map(|(&id, a)| view(id, a)).collect();
            out.sort_by(|a, b| a.handle.cmp(&b.handle));
            Ok(slice(out, off, limit))
        })
    }

    /// Sets your display name.
    pub fn @@ll_athlete_rename(&mut self, «token: &str, name: &str») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            check_word(name)?;
            c.athletes.get_mut(&me).unwrap().name = name.to_string();
            Ok(())
        })
    }

    /// Hides or shows your training.
    pub fn @@ll_athlete_set_hidden(&mut self, «token: &str, hidden: bool») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            c.athletes.get_mut(&me).unwrap().hidden = hidden;
            Ok(())
        })
    }

    /// An athlete's training totals.
    pub fn @@ll_athlete_stats(&mut self, «token: &str, athlete: i64») -> Result<Stats, Error> {
        self.call(token, true, |c, me| {
            c.athlete(athlete)?;
            c.see(me, athlete)?;
            let mine: BTreeSet<i64> = c.workouts.iter().filter(|(_, w)| w.athlete == athlete).map(|(&id, _)| id).collect();
            let sets: Vec<&Set> = c.sets.values().filter(|s| mine.contains(&s.workout)).collect();
            Ok(Stats {
                workouts: mine.len() as i64,
                sets: sets.len() as i64,
                volume: sets.iter().map(|s| s.grams * s.reps).sum(),
                records: c.records.values().filter(|r| r.athlete == athlete).count() as i64,
            })
        })
    }

    // Exercises.

    pub fn @@ll_exercise_get(&mut self, «token: &str, exercise: i64») -> Result<Exercise, Error> {
        self.call(token, true, |c, _| c.exercise(exercise).cloned())
    }

    pub fn @@ll_exercise_find(&mut self, «token: &str, name: &str») -> Result<Exercise, Error> {
        self.call(token, true, |c, _| {
            check_slug(name)?;
            c.exercises.values().find(|e| e.name == name).cloned().ok_or_else(|| Error::NotFound(format!("no exercise {name}")))
        })
    }

    pub fn @@ll_exercises_get_many(&mut self, «token: &str, ids: &[i64]») -> Result<Vec<Exercise>, Error> {
        self.call(token, true, |c, _| id_list(ids, BATCH_MAX)?.into_iter().map(|id| c.exercise(id).cloned()).collect())
    }

    /// A page of exercises by id.
    pub fn @@ll_exercises_list(&mut self, «token: &str, cursor: &str, limit: i64») -> Result<Page<Exercise>, Error> {
        self.call(token, true, |c, _| {
            let off = cursor_offset(cursor, limit)?;
            Ok(slice(c.exercises.values().cloned().collect(), off, limit))
        })
    }

    /// A page of a group's exercises by name.
    pub fn @@ll_exercises_in_group(&mut self, «token: &str, group: &str, cursor: &str, limit: i64») -> Result<Page<Exercise>, Error> {
        self.call(token, true, |c, _| {
            let off = cursor_offset(cursor, limit)?;
            check_slug(group)?;
            let mut out: Vec<Exercise> = c.exercises.values().filter(|e| e.group == group).cloned().collect();
            out.sort_by(|a, b| a.name.cmp(&b.name));
            Ok(slice(out, off, limit))
        })
    }

    /// Adds an exercise to the catalog and returns its id.
    pub fn @@ll_exercise_create(&mut self, «token: &str, name: &str, group: &str») -> Result<i64, Error> {
        self.call(token, true, |c, _| {
            check_slug(name)?;
            check_slug(group)?;
            if c.exercises.values().any(|e| e.name == name) {
                return Err(Error::Conflict(format!("exercise {name} exists")));
            }
            let id = c.new_id();
            c.exercises.insert(id, Exercise { id, name: name.into(), group: group.into() });
            Ok(id)
        })
    }

    // Workouts.

    /// Creates an empty workout of yours and returns its id.
    pub fn @@ll_workout_create(&mut self, «token: &str, day: i64, title: &str») -> Result<i64, Error> {
        self.call(token, true, |c, me| {
            check_day(day)?;
            check_word(title)?;
            Ok(c.make_workout(me, day, title, ""))
        })
    }

    pub fn @@ll_workout_get(&mut self, «token: &str, workout: i64») -> Result<Workout, Error> {
        self.call(token, true, |c, me| {
            c.see(me, c.workout(workout)?.athlete)?;
            Ok(c.workout_views(&[workout]).remove(0))
        })
    }

    /// The athlete's workout with a key.
    pub fn @@ll_workout_find(&mut self, «token: &str, athlete: i64, key: &str») -> Result<Workout, Error> {
        self.call(token, true, |c, me| {
            check_word(key)?;
            c.athlete(athlete)?;
            c.see(me, athlete)?;
            let id = c.workouts.iter().find(|(_, w)| w.athlete == athlete && w.key == key).map(|(&id, _)| id);
            let id = id.ok_or_else(|| Error::NotFound(format!("no workout with key {key}")))?;
            Ok(c.workout_views(&[id]).remove(0))
        })
    }

    pub fn @@ll_workouts_get_many(&mut self, «token: &str, ids: &[i64]») -> Result<Vec<Workout>, Error> {
        self.call(token, true, |c, me| {
            let ids = id_list(ids, BATCH_MAX)?;
            let owners = ids.iter().map(|&id| Ok(c.workout(id)?.athlete)).collect::<Result<Vec<i64>, Error>>()?;
            for a in owners {
                c.see(me, a)?;
            }
            Ok(c.workout_views(&ids))
        })
    }

    /// A page of the athlete's workouts on days first to last, by day then id.
    pub fn @@ll_workouts_list(&mut self, «token: &str, athlete: i64, first: i64, last: i64, cursor: &str, limit: i64») -> Result<Page<Workout>, Error> {
        self.call(token, true, |c, me| {
            let off = cursor_offset(cursor, limit)?;
            check_day(first)?;
            check_day(last)?;
            if first > last {
                return Err(invalid("first day after last"));
            }
            c.athlete(athlete)?;
            c.see(me, athlete)?;
            let mut ids: Vec<(i64, i64)> = c
                .workouts
                .iter()
                .filter(|(_, w)| w.athlete == athlete && (first..=last).contains(&w.day))
                .map(|(&id, w)| (w.day, id))
                .collect();
            ids.sort_unstable();
            let ids: Vec<i64> = ids.into_iter().map(|p| p.1).collect();
            Ok(slice(c.workout_views(&ids), off, limit))
        })
    }

    /// A page of the workouts of athletes you follow, latest day first, then highest id.
    pub fn @@ll_feed(&mut self, «token: &str, cursor: &str, limit: i64») -> Result<Page<Workout>, Error> {
        self.call(token, true, |c, me| {
            let off = cursor_offset(cursor, limit)?;
            let mut ids: Vec<(i64, i64)> = c
                .workouts
                .iter()
                .filter(|(_, w)| c.follows.contains(&(me, w.athlete)) && c.can_see(me, w.athlete))
                .map(|(&id, w)| (w.day, id))
                .collect();
            ids.sort_unstable_by(|a, b| b.cmp(a));
            let ids: Vec<i64> = ids.into_iter().map(|p| p.1).collect();
            Ok(slice(c.workout_views(&ids), off, limit))
        })
    }

    fn own_workout(&mut self, me: i64, workout: i64) -> Result<&mut WorkoutRow, Error> {
        Client::own(me, self.workout(workout)?.athlete)?;
        Ok(self.workouts.get_mut(&workout).unwrap())
    }

    pub fn @@ll_workout_rename(&mut self, «token: &str, workout: i64, title: &str») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            check_word(title)?;
            c.own_workout(me, workout)?.title = title.to_string();
            Ok(())
        })
    }

    pub fn @@ll_workout_move(&mut self, «token: &str, workout: i64, day: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            check_day(day)?;
            c.own_workout(me, workout)?.day = day;
            Ok(())
        })
    }

    /// Deletes a workout with its sets, tags and comments.
    pub fn @@ll_workout_delete(&mut self, «token: &str, workout: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            c.own_workout(me, workout)?;
            c.workouts.remove(&workout);
            c.sets.retain(|_, s| s.workout != workout);
            c.tags.retain(|t| t.0 != workout);
            c.comments.retain(|_, k| !(k.kind == "workout" && k.target == workout));
            Ok(())
        })
    }

    /// Copies a workout you can see into a new one of yours and returns its id.
    pub fn @@ll_workout_copy(&mut self, «token: &str, workout: i64, day: i64») -> Result<i64, Error> {
        self.call(token, true, |c, me| {
            check_day(day)?;
            let src = c.workout(workout)?.clone();
            c.see(me, src.athlete)?;
            let w = c.make_workout(me, day, &src.title, "");
            for s in c.sets_of(workout) {
                c.add_set(w, s.exercise, s.grams, s.reps);
            }
            Ok(w)
        })
    }

    pub fn @@ll_workout_tag(&mut self, «token: &str, workout: i64, tag: &str») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            check_slug(tag)?;
            c.own_workout(me, workout)?;
            if c.tags.contains(&(workout, tag.to_string())) {
                return Err(Error::Conflict(format!("already tagged {tag}")));
            }
            if c.tags.iter().filter(|t| t.0 == workout).count() >= TAGS_MAX {
                return Err(conflict("too many tags"));
            }
            c.tags.insert((workout, tag.to_string()));
            Ok(())
        })
    }

    pub fn @@ll_workout_untag(&mut self, «token: &str, workout: i64, tag: &str») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            check_slug(tag)?;
            c.own_workout(me, workout)?;
            if !c.tags.remove(&(workout, tag.to_string())) {
                return Err(Error::NotFound(format!("not tagged {tag}")));
            }
            Ok(())
        })
    }

    /// A workout's tags in ascending order.
    pub fn @@ll_workout_tags(&mut self, «token: &str, workout: i64») -> Result<Vec<String>, Error> {
        self.call(token, true, |c, me| {
            c.see(me, c.workout(workout)?.athlete)?;
            Ok(c.tags.iter().filter(|t| t.0 == workout).map(|t| t.1.clone()).collect())
        })
    }

    /// A page of the athlete's workouts with a tag, by id.
    pub fn @@ll_workouts_tagged(&mut self, «token: &str, athlete: i64, tag: &str, cursor: &str, limit: i64») -> Result<Page<Workout>, Error> {
        self.call(token, true, |c, me| {
            let off = cursor_offset(cursor, limit)?;
            check_slug(tag)?;
            c.athlete(athlete)?;
            c.see(me, athlete)?;
            let ids: Vec<i64> = c
                .workouts
                .iter()
                .filter(|&(&id, w)| w.athlete == athlete && c.tags.contains(&(id, tag.to_string())))
                .map(|(&id, _)| id)
                .collect();
            Ok(slice(c.workout_views(&ids), off, limit))
        })
    }

    // Sets.

    /// Adds a set to a workout of yours and returns its id.
    pub fn @@ll_set_add(&mut self, «token: &str, workout: i64, exercise: i64, grams: i64, reps: i64») -> Result<i64, Error> {
        self.call(token, true, |c, me| {
            check_load(grams, reps)?;
            let owner = c.workout(workout)?.athlete;
            c.exercise(exercise)?;
            Client::own(me, owner)?;
            if c.sets_of(workout).len() >= SETS_MAX {
                return Err(conflict("workout is full"));
            }
            Ok(c.add_set(workout, exercise, grams, reps))
        })
    }

    pub fn @@ll_set_get(&mut self, «token: &str, set: i64») -> Result<Set, Error> {
        self.call(token, true, |c, me| {
            let s = lookup(&c.sets, set, "set")?;
            c.see(me, c.workouts[&s.workout].athlete)?;
            Ok(s.clone())
        })
    }

    /// Changes a set's weight and reps.
    pub fn @@ll_set_update(&mut self, «token: &str, set: i64, grams: i64, reps: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            check_load(grams, reps)?;
            let s = lookup(&c.sets, set, "set")?.clone();
            let w = c.workouts[&s.workout].clone();
            Client::own(me, w.athlete)?;
            let row = c.sets.get_mut(&set).unwrap();
            (row.grams, row.reps) = (grams, reps);
            c.bump(w.athlete, s.exercise, grams, reps, w.day, s.workout);
            Ok(())
        })
    }

    pub fn @@ll_set_delete(&mut self, «token: &str, set: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            let w = lookup(&c.sets, set, "set")?.workout;
            Client::own(me, c.workouts[&w].athlete)?;
            c.sets.remove(&set);
            Ok(())
        })
    }

    /// A page of a workout's sets by id.
    pub fn @@ll_sets_list(&mut self, «token: &str, workout: i64, cursor: &str, limit: i64») -> Result<Page<Set>, Error> {
        self.call(token, true, |c, me| {
            let off = cursor_offset(cursor, limit)?;
            c.see(me, c.workout(workout)?.athlete)?;
            Ok(slice(c.sets_of(workout), off, limit))
        })
    }

    /// Every set of up to 20 workouts, by workout id then set id.
    pub fn @@ll_sets_for_workouts(&mut self, «token: &str, ids: &[i64]») -> Result<Vec<Set>, Error> {
        self.call(token, true, |c, me| {
            let ids = id_list(ids, SET_BATCH_MAX)?;
            let owners = ids.iter().map(|&id| Ok(c.workout(id)?.athlete)).collect::<Result<Vec<i64>, Error>>()?;
            for a in owners {
                c.see(me, a)?;
            }
            Ok(ids.iter().flat_map(|&w| c.sets_of(w)).collect())
        })
    }

    /// A page of the athlete's sets of an exercise, by id.
    pub fn @@ll_sets_by_exercise(&mut self, «token: &str, athlete: i64, exercise: i64, cursor: &str, limit: i64») -> Result<Page<Set>, Error> {
        self.call(token, true, |c, me| {
            let off = cursor_offset(cursor, limit)?;
            c.athlete(athlete)?;
            c.exercise(exercise)?;
            c.see(me, athlete)?;
            let out: Vec<Set> =
                c.sets.values().filter(|s| s.exercise == exercise && c.workouts[&s.workout].athlete == athlete).cloned().collect();
            Ok(slice(out, off, limit))
        })
    }

    // Personal records.

    pub fn @@ll_record_get(&mut self, «token: &str, record: i64») -> Result<Record, Error> {
        self.call(token, true, |c, me| {
            let r = lookup(&c.records, record, "record")?;
            c.see(me, r.athlete)?;
            Ok(r.clone())
        })
    }

    /// The athlete's record for an exercise.
    pub fn @@ll_record_find(&mut self, «token: &str, athlete: i64, exercise: i64») -> Result<Record, Error> {
        self.call(token, true, |c, me| {
            c.athlete(athlete)?;
            c.exercise(exercise)?;
            c.see(me, athlete)?;
            c.records.values().find(|r| r.athlete == athlete && r.exercise == exercise).cloned().ok_or_else(|| not_found("no record"))
        })
    }

    pub fn @@ll_records_get_many(&mut self, «token: &str, ids: &[i64]») -> Result<Vec<Record>, Error> {
        self.call(token, true, |c, me| {
            let rs = id_list(ids, BATCH_MAX)?.into_iter().map(|id| lookup(&c.records, id, "record").cloned()).collect::<Result<Vec<Record>, Error>>()?;
            for r in &rs {
                c.see(me, r.athlete)?;
            }
            Ok(rs)
        })
    }

    /// A page of the athlete's records by exercise id.
    pub fn @@ll_records_list(&mut self, «token: &str, athlete: i64, cursor: &str, limit: i64») -> Result<Page<Record>, Error> {
        self.call(token, true, |c, me| {
            let off = cursor_offset(cursor, limit)?;
            c.athlete(athlete)?;
            c.see(me, athlete)?;
            Ok(c.record_page(athlete, 0, off, limit))
        })
    }

    /// A page of the athlete's records from a day on, by exercise id.
    pub fn @@ll_records_since(&mut self, «token: &str, athlete: i64, day: i64, cursor: &str, limit: i64») -> Result<Page<Record>, Error> {
        self.call(token, true, |c, me| {
            let off = cursor_offset(cursor, limit)?;
            check_day(day)?;
            c.athlete(athlete)?;
            c.see(me, athlete)?;
            Ok(c.record_page(athlete, day, off, limit))
        })
    }

    // Clubs.

    /// Founds a club you own and returns its id.
    pub fn @@ll_club_create(&mut self, «token: &str, name: &str, open: bool») -> Result<i64, Error> {
        self.call(token, true, |c, me| {
            check_slug(name)?;
            if c.club_id_by_name(name).is_some() {
                return Err(Error::Conflict(format!("club {name} exists")));
            }
            let id = c.new_id();
            c.clubs.insert(id, ClubRow { name: name.into(), owner: me, open });
            c.members.push(MemberRow { club: id, athlete: me, role: "owner".into(), since: c.today });
            Ok(id)
        })
    }

    pub fn @@ll_club_get(&mut self, «token: &str, club: i64») -> Result<Club, Error> {
        self.call(token, true, |c, _| {
            c.club(club)?;
            Ok(c.club_view(club))
        })
    }

    pub fn @@ll_club_find(&mut self, «token: &str, name: &str») -> Result<Club, Error> {
        self.call(token, true, |c, _| {
            check_slug(name)?;
            let id = c.club_id_by_name(name).ok_or_else(|| Error::NotFound(format!("no club {name}")))?;
            Ok(c.club_view(id))
        })
    }

    /// A page of clubs by id.
    pub fn @@ll_clubs_list(&mut self, «token: &str, cursor: &str, limit: i64») -> Result<Page<Club>, Error> {
        self.call(token, true, |c, _| {
            let off = cursor_offset(cursor, limit)?;
            Ok(slice(c.clubs.keys().map(|&id| c.club_view(id)).collect(), off, limit))
        })
    }

    /// A page of the clubs an athlete belongs to, by id.
    pub fn @@ll_clubs_of(&mut self, «token: &str, athlete: i64, cursor: &str, limit: i64») -> Result<Page<Club>, Error> {
        self.call(token, true, |c, _| {
            let off = cursor_offset(cursor, limit)?;
            c.athlete(athlete)?;
            let ids: BTreeSet<i64> = c.members.iter().filter(|m| m.athlete == athlete).map(|m| m.club).collect();
            Ok(slice(ids.into_iter().map(|id| c.club_view(id)).collect(), off, limit))
        })
    }

    /// Joins an open club or one that invited you.
    pub fn @@ll_club_join(&mut self, «token: &str, club: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            let open = c.club(club)?.open;
            let member = !c.role(club, me).is_empty();
            let invited = c.invites.contains(&(club, me));
            if !(open || member || invited) {
                return Err(denied("club is closed"));
            }
            if member {
                return Err(conflict("already a member"));
            }
            c.invites.remove(&(club, me));
            c.members.push(MemberRow { club, athlete: me, role: "member".into(), since: c.today });
            Ok(())
        })
    }

    pub fn @@ll_club_leave(&mut self, «token: &str, club: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            c.club(club)?;
            match c.role(club, me) {
                "" => return Err(not_found("not a member")),
                "owner" => return Err(conflict("the owner cannot leave")),
                _ => {}
            }
            c.drop_member(club, me);
            Ok(())
        })
    }

    /// A page of a club's members by athlete id.
    pub fn @@ll_club_members(&mut self, «token: &str, club: i64, cursor: &str, limit: i64») -> Result<Page<Member>, Error> {
        self.call(token, true, |c, _| {
            let off = cursor_offset(cursor, limit)?;
            c.club(club)?;
            let mut out: Vec<Member> = c
                .members
                .iter()
                .filter(|m| m.club == club)
                .map(|m| Member { athlete: m.athlete, role: m.role.clone(), since: m.since })
                .collect();
            out.sort_by_key(|m| m.athlete);
            Ok(slice(out, off, limit))
        })
    }

    pub fn @@ll_club_role(&mut self, «token: &str, club: i64, athlete: i64») -> Result<String, Error> {
        self.call(token, true, |c, _| {
            c.club(club)?;
            c.athlete(athlete)?;
            match c.role(club, athlete) {
                "" => Err(not_found("not a member")),
                r => Ok(r.to_string()),
            }
        })
    }

    /// Makes a member an admin or a plain member.
    pub fn @@ll_club_set_role(&mut self, «token: &str, club: i64, athlete: i64, role: &str») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            if role != "admin" && role != "member" {
                return Err(Error::Invalid(format!("bad role {role:?}")));
            }
            let owner = c.club(club)?.owner;
            c.athlete(athlete)?;
            if c.role(club, athlete).is_empty() {
                return Err(not_found("not a member"));
            }
            if owner != me {
                return Err(denied("not the owner"));
            }
            if athlete == owner {
                return Err(conflict("the owner keeps its role"));
            }
            c.member(club, athlete).unwrap().role = role.to_string();
            Ok(())
        })
    }

    /// Removes a member.
    pub fn @@ll_club_kick(&mut self, «token: &str, club: i64, athlete: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            c.club(club)?;
            c.athlete(athlete)?;
            let target = c.role(club, athlete).to_string();
            if target.is_empty() {
                return Err(not_found("not a member"));
            }
            let mine = c.role(club, me);
            if !(mine == "owner" || (mine == "admin" && target == "member")) {
                return Err(denied("not allowed"));
            }
            if target == "owner" {
                return Err(conflict("the owner cannot be removed"));
            }
            c.drop_member(club, athlete);
            Ok(())
        })
    }

    /// Invites an athlete to a club.
    pub fn @@ll_club_invite(&mut self, «token: &str, club: i64, athlete: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            c.club(club)?;
            c.athlete(athlete)?;
            if !c.is_admin(club, me) {
                return Err(denied("not an admin"));
            }
            if !c.role(club, athlete).is_empty() || c.invites.contains(&(club, athlete)) {
                return Err(conflict("already a member or invited"));
            }
            c.invites.insert((club, athlete));
            Ok(())
        })
    }

    /// A page of the ids of invited athletes, ascending.
    pub fn @@ll_club_invites(&mut self, «token: &str, club: i64, cursor: &str, limit: i64») -> Result<Page<i64>, Error> {
        self.call(token, true, |c, me| {
            let off = cursor_offset(cursor, limit)?;
            c.club(club)?;
            if !c.is_admin(club, me) {
                return Err(denied("not an admin"));
            }
            Ok(slice(c.invites.iter().filter(|p| p.0 == club).map(|p| p.1).collect(), off, limit))
        })
    }

    /// Renames a club you own.
    pub fn @@ll_club_rename(&mut self, «token: &str, club: i64, name: &str») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            check_slug(name)?;
            if c.club(club)?.owner != me {
                return Err(denied("not the owner"));
            }
            if c.club_id_by_name(name).is_some() {
                return Err(Error::Conflict(format!("club {name} exists")));
            }
            c.clubs.get_mut(&club).unwrap().name = name.to_string();
            Ok(())
        })
    }

    /// Makes a member the owner of a club you own.
    pub fn @@ll_club_transfer(&mut self, «token: &str, club: i64, athlete: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            let owner = c.club(club)?.owner;
            c.athlete(athlete)?;
            if c.role(club, athlete).is_empty() {
                return Err(not_found("not a member"));
            }
            if owner != me {
                return Err(denied("not the owner"));
            }
            if athlete == me {
                return Err(conflict("already the owner"));
            }
            c.member(club, me).unwrap().role = "admin".into();
            c.member(club, athlete).unwrap().role = "owner".into();
            c.clubs.get_mut(&club).unwrap().owner = athlete;
            Ok(())
        })
    }

    // Comments.

    /// Comments on a workout, a record or a club and returns the comment's id.
    pub fn @@ll_comment_post(&mut self, «token: &str, kind: &str, target: i64, text: &str») -> Result<i64, Error> {
        self.call(token, true, |c, me| {
            check_kind(kind)?;
            check_text(text)?;
            let owner = c.target(kind, target)?;
            if kind == "club" {
                if c.role(target, me).is_empty() {
                    return Err(denied("not a member"));
                }
            } else {
                c.see(me, owner)?;
            }
            let fault = c.fault("post");
            if fault == "retryable" || fault == "failed" {
                return Err(Error::Retryable("try again".into()));
            }
            let id = c.new_id();
            let day = c.today;
            c.comments.insert(id, Comment { id, author: me, kind: kind.into(), target, day, text: text.into() });
            if fault == "lost" {
                return Err(Error::Retryable("try again".into()));
            }
            Ok(id)
        })
    }

    pub fn @@ll_comment_get(&mut self, «token: &str, comment: i64») -> Result<Comment, Error> {
        self.call(token, true, |c, me| {
            let k = lookup(&c.comments, comment, "comment")?;
            c.see_target(me, &k.kind, k.target)?;
            Ok(k.clone())
        })
    }

    /// Replaces the text of your comment.
    pub fn @@ll_comment_edit(&mut self, «token: &str, comment: i64, text: &str») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            check_text(text)?;
            Client::own(me, lookup(&c.comments, comment, "comment")?.author)?;
            c.comments.get_mut(&comment).unwrap().text = text.to_string();
            Ok(())
        })
    }

    pub fn @@ll_comment_delete(&mut self, «token: &str, comment: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            let k = lookup(&c.comments, comment, "comment")?;
            let owner = c.target(&k.kind, k.target)?;
            let allowed = if k.kind == "club" { c.is_admin(k.target, me) } else { owner == me };
            if k.author != me && !allowed {
                return Err(denied("not allowed"));
            }
            c.comments.remove(&comment);
            Ok(())
        })
    }

    /// A page of the comments on a target, by id.
    pub fn @@ll_comments_list(&mut self, «token: &str, kind: &str, target: i64, cursor: &str, limit: i64») -> Result<Page<Comment>, Error> {
        self.call(token, true, |c, me| {
            let off = cursor_offset(cursor, limit)?;
            check_kind(kind)?;
            c.see_target(me, kind, target)?;
            let out: Vec<Comment> = c.comments.values().filter(|k| k.kind == kind && k.target == target).cloned().collect();
            Ok(slice(out, off, limit))
        })
    }

    /// A page of an athlete's comments you can see, by id.
    pub fn @@ll_comments_by(&mut self, «token: &str, athlete: i64, cursor: &str, limit: i64») -> Result<Page<Comment>, Error> {
        self.call(token, true, |c, me| {
            let off = cursor_offset(cursor, limit)?;
            c.athlete(athlete)?;
            let mut out = Vec::new();
            for k in c.comments.values() {
                let owner = c.target(&k.kind, k.target)?;
                if k.author == athlete && (owner == 0 || c.can_see(me, owner)) {
                    out.push(k.clone());
                }
            }
            Ok(slice(out, off, limit))
        })
    }

    pub fn @@ll_comments_count(&mut self, «token: &str, kind: &str, target: i64») -> Result<i64, Error> {
        self.call(token, true, |c, me| {
            check_kind(kind)?;
            c.see_target(me, kind, target)?;
            Ok(c.comments.values().filter(|k| k.kind == kind && k.target == target).count() as i64)
        })
    }

    // Follows.

    pub fn @@ll_follow(&mut self, «token: &str, athlete: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            c.athlete(athlete)?;
            if athlete == me || !c.follows.insert((me, athlete)) {
                return Err(conflict("cannot follow"));
            }
            Ok(())
        })
    }

    pub fn @@ll_unfollow(&mut self, «token: &str, athlete: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            c.athlete(athlete)?;
            if !c.follows.remove(&(me, athlete)) {
                return Err(not_found("not following"));
            }
            Ok(())
        })
    }

    /// A page of the ids of the athlete's followers, ascending.
    pub fn @@ll_followers(&mut self, «token: &str, athlete: i64, cursor: &str, limit: i64») -> Result<Page<i64>, Error> {
        self.call(token, true, |c, _| c.follow_ids(athlete, true, cursor, limit))
    }

    /// A page of the ids of the athletes the athlete follows, ascending.
    pub fn @@ll_following(&mut self, «token: &str, athlete: i64, cursor: &str, limit: i64») -> Result<Page<i64>, Error> {
        self.call(token, true, |c, _| c.follow_ids(athlete, false, cursor, limit))
    }

    /// Whether follower follows followee.
    pub fn @@ll_follows(&mut self, «token: &str, follower: i64, followee: i64») -> Result<bool, Error> {
        self.call(token, true, |c, _| {
            c.athlete(follower)?;
            c.athlete(followee)?;
            Ok(c.follows.contains(&(follower, followee)))
        })
    }

    // Uploads.

    /// Opens an upload of a workout of yours and returns its id.
    pub fn @@ll_upload_begin(&mut self, «token: &str, day: i64, title: &str, key: &str») -> Result<i64, Error> {
        self.call(token, true, |c, me| {
            check_day(day)?;
            check_word(title)?;
            if !key.is_empty() {
                check_word(key)?;
                let taken = c.workouts.values().any(|w| w.athlete == me && w.key == key)
                    || c.uploads.values().any(|u| u.athlete == me && u.key == key && u.state != "committed");
                if taken {
                    return Err(Error::Conflict(format!("key {key} in use")));
                }
            }
            let fault = c.fault("begin");
            if fault == "retryable" || fault == "failed" {
                return Err(Error::Retryable("try again".into()));
            }
            let id = c.new_id();
            let row = UploadRow {
                athlete: me,
                day,
                title: title.into(),
                key: key.into(),
                state: "open".into(),
                workout: 0,
                lines: Vec::new(),
            };
            c.uploads.insert(id, row);
            if fault == "lost" {
                return Err(Error::Retryable("try again".into()));
            }
            Ok(id)
        })
    }

    /// Adds a line to an open upload and returns how many it has.
    pub fn @@ll_upload_add(&mut self, «token: &str, upload: i64, exercise: i64, grams: i64, reps: i64») -> Result<i64, Error> {
        self.call(token, true, |c, me| {
            check_load(grams, reps)?;
            let owner = lookup(&c.uploads, upload, "upload")?.athlete;
            c.exercise(exercise)?;
            Client::own(me, owner)?;
            let u = &c.uploads[&upload];
            if u.state != "open" {
                return Err(Error::Conflict(format!("upload is {}", u.state)));
            }
            if u.lines.len() >= SETS_MAX {
                return Err(conflict("upload is full"));
            }
            let fault = c.fault("add");
            let u = c.uploads.get_mut(&upload).unwrap();
            match fault.as_str() {
                "retryable" => return Err(Error::Retryable("try again".into())),
                "failed" => {
                    u.state = "failed".into();
                    return Err(Error::Failed("upload damaged".into()));
                }
                _ => {}
            }
            u.lines.push((exercise, grams, reps));
            if fault == "lost" {
                return Err(Error::Retryable("try again".into()));
            }
            Ok(u.lines.len() as i64)
        })
    }

    /// Creates the upload's workout and returns its id.
    pub fn @@ll_upload_commit(&mut self, «token: &str, upload: i64») -> Result<i64, Error> {
        self.call(token, true, |c, me| {
            let u = c.upload(me, upload)?.clone();
            if u.state != "open" {
                return Err(Error::Conflict(format!("upload is {}", u.state)));
            }
            if u.lines.is_empty() {
                return Err(conflict("upload is empty"));
            }
            let fault = c.fault("commit");
            if fault == "retryable" {
                return Err(Error::Retryable("try again".into()));
            }
            if fault == "failed" {
                c.uploads.get_mut(&upload).unwrap().state = "failed".into();
                return Err(Error::Failed("upload damaged".into()));
            }
            let w = c.make_workout(me, u.day, &u.title, &u.key);
            for &(e, g, r) in &u.lines {
                c.add_set(w, e, g, r);
            }
            let row = c.uploads.get_mut(&upload).unwrap();
            (row.state, row.workout, row.lines) = ("committed".into(), w, Vec::new());
            if fault == "lost" {
                return Err(Error::Retryable("try again".into()));
            }
            Ok(w)
        })
    }

    /// Deletes an open or failed upload.
    pub fn @@ll_upload_abort(&mut self, «token: &str, upload: i64») -> Result<(), Error> {
        self.call(token, true, |c, me| {
            if c.upload(me, upload)?.state == "committed" {
                return Err(conflict("upload is committed"));
            }
            c.uploads.remove(&upload);
            Ok(())
        })
    }

    pub fn @@ll_upload_get(&mut self, «token: &str, upload: i64») -> Result<Upload, Error> {
        self.call(token, true, |c, me| Ok(upload_view(upload, c.upload(me, upload)?)))
    }

    /// A page of your uploads by id.
    pub fn @@ll_uploads_list(&mut self, «token: &str, cursor: &str, limit: i64») -> Result<Page<Upload>, Error> {
        self.call(token, true, |c, me| {
            let off = cursor_offset(cursor, limit)?;
            let out: Vec<Upload> = c.uploads.iter().filter(|(_, u)| u.athlete == me).map(|(&id, u)| upload_view(id, u)).collect();
            Ok(slice(out, off, limit))
        })
    }
}

/// Loads the site. Not counted as a call.
pub fn connect() -> Client {
    let text = std::fs::read_to_string(FIXTURE).unwrap_or_default();
    Client::new(&text, Some(STATE))
}
