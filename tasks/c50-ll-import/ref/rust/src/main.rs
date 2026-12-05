mod liftlog;

use liftlog::{Client, Error};
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

/// Makes calls with a token, riding out the rate limit, expired tokens and
/// retryable trouble, which on this site never takes effect.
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
                Err(Error::Retryable(_)) => {}
                r => return r,
            }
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

struct Importer {
    s: Session,
    me: i64,
    exercises: HashMap<String, Option<i64>>,
}

impl Importer {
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
        let upload = match self.s.call(|c, t| c.@@ll_upload_begin(«t, w.day, &w.title, key»)) {
            Ok(id) => id,
            Err(Error::Invalid(_)) => return Ok((format!("{key}: invalid"), false)),
            Err(e) => return Err(e),
        };
        for (&ex, &(_, grams, reps)) in ids.iter().zip(&w.sets) {
            match self.s.call(|c, t| c.@@ll_upload_add(«t, upload, ex, grams, reps»)) {
                Ok(_) => {}
                Err(Error::Invalid(_)) => {
                    self.s.call(|c, t| c.@@ll_upload_abort(«t, upload»))?;
                    return Ok((format!("{key}: invalid"), false));
                }
                Err(e) => return Err(e),
            }
        }
        let id = self.s.call(|c, t| c.@@ll_upload_commit(«t, upload»))?;
        Ok((format!("{key}: imported as {id}"), true))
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
    let mut im = Importer { s, me, exercises: HashMap::new() };
    let mut out = String::new();
    let mut imported = 0;
    for w in parse(lines) {
        let (line, done) = im.run(&w).unwrap();
        writeln!(out, "{line}").unwrap();
        imported += usize::from(done);
    }
    writeln!(out, "imported {imported}").unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
