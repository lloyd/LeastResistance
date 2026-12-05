mod liftlog;

use liftlog::{Client, Error, Upload};
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const ATTEMPTS: usize = 3;

/// Makes calls with a token, riding out the rate limit and expired tokens.
struct Session {
    client: Client,
    handle: String,
    password: String,
    token: String,
}

impl Session {
    fn relogin(&mut self) -> Result<(), Error> {
        self.token = self.client.@@ll_login(«&self.handle, &self.password»)?;
        Ok(())
    }

    /// Waits out the rate limit's window. Neither call here is metered.
    fn pause(&mut self) -> Result<(), Error> {
        let ticks = loop {
            match self.client.@@ll_retry_after(«&self.token») {
                Err(Error::Expired(_)) => self.relogin()?,
                r => break r?,
            }
        };
        if ticks == 0 {
            return Ok(());
        }
        loop {
            match self.client.@@ll_wait(«&self.token, ticks») {
                Err(Error::Expired(_)) => self.relogin()?,
                r => return r,
            }
        }
    }

    fn call<T>(&mut self, mut f: impl FnMut(&mut Client, &str) -> Result<T, Error>) -> Result<T, Error> {
        loop {
            match f(&mut self.client, &self.token) {
                Err(Error::RateLimited(_)) => self.pause()?,
                Err(Error::Expired(_)) => self.relogin()?,
                r => return r,
            }
        }
    }

    fn uploads(&mut self) -> Result<Vec<Upload>, Error> {
        let mut items = Vec::new();
        let mut cursor = String::new();
        loop {
            let (page, next) = self.call(|c, t| c.@@ll_uploads_list(«t, &cursor, 50»))?;
            items.extend(page);
            if next.is_empty() {
                return Ok(items);
            }
            cursor = next;
        }
    }
}

struct Workout {
    key: String,
    day: i64,
    title: String,
    sets: Vec<(String, i64, i64)>,
}

fn parse<'a>(lines: impl Iterator<Item = &'a str>) -> Vec<Workout> {
    let mut out: Vec<Workout> = Vec::new();
    for line in lines {
        let f: Vec<&str> = line.split_whitespace().collect();
        match f.as_slice() {
            ["workout", key, day, title] => {
                out.push(Workout { key: key.to_string(), day: day.parse().unwrap(), title: title.to_string(), sets: Vec::new() })
            }
            ["set", name, grams, reps] => {
                if let Some(w) = out.last_mut() {
                    w.sets.push((name.to_string(), grams.parse().unwrap(), reps.parse().unwrap()));
                }
            }
            _ => {}
        }
    }
    out
}

/// How one attempt at an upload ended, when it did not end in a workout.
enum Stop {
    Invalid,
    Broken,
    Other(Error),
}

impl From<Error> for Stop {
    fn from(e: Error) -> Self {
        match e {
            Error::Invalid(_) => Stop::Invalid,
            Error::Failed(_) => Stop::Broken,
            e => Stop::Other(e),
        }
    }
}

struct Importer {
    s: Session,
    me: i64,
    exercises: HashMap<String, Option<i64>>,
}

impl Importer {
    fn begin(&mut self, w: &Workout) -> Result<i64, Stop> {
        let mut lost = false;
        loop {
            match self.s.call(|c, t| c.@@ll_upload_begin(«t, w.day, &w.title, &w.key»)) {
                Err(Error::Retryable(_)) => lost = true,
                Err(Error::Conflict(_)) if lost => {
                    // Only an earlier attempt whose answer was lost holds the key now.
                    let ups = self.s.uploads()?;
                    let up = ups.iter().find(|u| u.key == w.key && u.state == "open");
                    return Ok(up.expect("lost upload is listed").id);
                }
                r => return Ok(r?),
            }
        }
    }

    fn add(&mut self, upload: i64, have: i64, exercise: i64, grams: i64, reps: i64) -> Result<(), Stop> {
        loop {
            match self.s.call(|c, t| c.@@ll_upload_add(«t, upload, exercise, grams, reps»)) {
                Err(Error::Retryable(_)) => {
                    if self.s.call(|c, t| c.@@ll_upload_get(«t, upload»))?.lines == have + 1 {
                        return Ok(());
                    }
                }
                r => {
                    r?;
                    return Ok(());
                }
            }
        }
    }

    fn commit(&mut self, upload: i64) -> Result<i64, Stop> {
        let mut retried = false;
        loop {
            match self.s.call(|c, t| c.@@ll_upload_commit(«t, upload»)) {
                Err(Error::Retryable(_)) => retried = true,
                Err(Error::Conflict(_)) if retried => return Ok(self.s.call(|c, t| c.@@ll_upload_get(«t, upload»))?.workout),
                r => return Ok(r?),
            }
        }
    }

    /// One upload of the workout, aborted if it goes wrong.
    fn attempt(&mut self, w: &Workout, ids: &[i64]) -> Result<i64, Stop> {
        let upload = self.begin(w)?;
        let mut result = Ok(0);
        for (i, (&ex, &(_, grams, reps))) in ids.iter().zip(&w.sets).enumerate() {
            result = self.add(upload, i as i64, ex, grams, reps).map(|()| 0);
            if result.is_err() {
                break;
            }
        }
        if result.is_ok() {
            result = self.commit(upload);
        }
        if let Err(Stop::Invalid | Stop::Broken) = result {
            self.s.call(|c, t| c.@@ll_upload_abort(«t, upload»))?;
        }
        result
    }

    fn exercise_id(&mut self, name: &str) -> Result<Option<i64>, Error> {
        if let Some(&id) = self.exercises.get(name) {
            return Ok(id);
        }
        let id = match self.s.call(|c, t| c.@@ll_exercise_find(«t, name»)) {
            Ok(e) => Some(e.id),
            Err(Error::NotFound(_) | Error::Invalid(_)) => None,
            Err(e) => return Err(e),
        };
        self.exercises.insert(name.to_string(), id);
        Ok(id)
    }

    /// Imports one workout; returns the line to print and whether it was imported.
    fn run(&mut self, w: &Workout) -> Result<(String, bool), Error> {
        let (me, key) = (self.me, w.key.as_str());
        match self.s.call(|c, t| c.@@ll_workout_find(«t, me, key»)) {
            Ok(found) => return Ok((format!("{key}: exists as {}", found.id), false)),
            Err(Error::Invalid(_)) => return Ok((format!("{key}: invalid"), false)),
            Err(Error::NotFound(_)) => {}
            Err(e) => return Err(e),
        }
        if w.sets.is_empty() {
            return Ok((format!("{key}: empty"), false));
        }
        let mut ids = Vec::new();
        for (name, _, _) in &w.sets {
            match self.exercise_id(name)? {
                Some(id) => ids.push(id),
                None => return Ok((format!("{key}: unknown exercise {name}"), false)),
            }
        }
        for _ in 0..ATTEMPTS {
            match self.attempt(w, &ids) {
                Ok(id) => return Ok((format!("{key}: imported as {id}"), true)),
                Err(Stop::Invalid) => return Ok((format!("{key}: invalid"), false)),
                Err(Stop::Broken) => {}
                Err(Stop::Other(e)) => return Err(e),
            }
        }
        Ok((format!("{key}: failed"), false))
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines().filter(|l| !l.trim().is_empty());
    let head: Vec<String> = lines.next().unwrap().split_whitespace().map(String::from).collect();
    let mut client = liftlog::connect();
    let token = match client.@@ll_login(«&head[1], &head[2]») {
        Ok(token) => token,
        Err(Error::Denied(_)) => {
            println!("login denied");
            return;
        }
        Err(e) => panic!("{e}"),
    };
    let mut s = Session { client, handle: head[1].clone(), password: head[2].clone(), token };
    let me = s.call(|c, t| c.@@ll_whoami(«t»)).unwrap();
    let mut out = String::new();
    for u in s.uploads().unwrap() {
        if u.state != "committed" {
            s.call(|c, t| c.@@ll_upload_abort(«t, u.id»)).unwrap();
            writeln!(out, "aborted {}", u.id).unwrap();
        }
    }
    let mut im = Importer { s, me, exercises: HashMap::new() };
    let mut imported = 0;
    for w in parse(lines) {
        let (line, done) = im.run(&w).unwrap();
        writeln!(out, "{line}").unwrap();
        imported += usize::from(done);
    }
    writeln!(out, "imported {imported}").unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
