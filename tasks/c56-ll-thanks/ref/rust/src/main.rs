mod liftlog;

use liftlog::{Client, Comment, Error, Page};
use std::collections::{BTreeSet, HashMap, HashSet};
use std::io::{self, Read, Write};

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

    fn pages<T>(&mut self, mut fetch: impl FnMut(&mut Client, &str, &str) -> Result<Page<T>, Error>) -> Result<Vec<T>, Error> {
        let mut items = Vec::new();
        let mut cursor = String::new();
        loop {
            let (page, next) = self.call(|c, t| fetch(c, t, &cursor))?;
            items.extend(page);
            if next.is_empty() {
                return Ok(items);
            }
            cursor = next;
        }
    }
}

struct Thanker {
    s: Session,
    me: i64,
}

impl Thanker {
    fn comments(&mut self, workout: i64) -> Result<Vec<Comment>, Error> {
        self.s.pages(|c, t, cursor| c.@@ll_comments_list(«t, "workout", workout, cursor, 50»))
    }

    /// Posts a reply exactly once and returns its id.
    fn reply(&mut self, workout: i64, text: &str) -> Result<i64, Error> {
        loop {
            match self.s.call(|c, t| c.@@ll_comment_post(«t, "workout", workout, text»)) {
                Err(Error::Retryable(_)) => {
                    // A lost answer still left the reply behind.
                    let me = self.me;
                    if let Some(k) = self.comments(workout)?.into_iter().find(|k| k.author == me && k.text == text) {
                        return Ok(k.id);
                    }
                }
                r => return r,
            }
        }
    }

    fn thank(&mut self, first: i64, last: i64) -> Result<Vec<String>, Error> {
        let me = self.me;
        let head = format!("thank {first} {last}");
        let workouts = match self.s.pages(|c, t, cursor| c.@@ll_workouts_list(«t, me, first, last, cursor, 50»)) {
            Ok(w) => w,
            Err(Error::Invalid(_)) => return Ok(vec![format!("{head}: bad range")]),
            Err(e) => return Err(e),
        };
        let mut threads = Vec::new();
        for w in &workouts {
            threads.push((w.id, self.comments(w.id)?));
        }
        let authors: Vec<i64> =
            threads.iter().flat_map(|(_, ks)| ks.iter().map(|k| k.author)).filter(|&a| a != me).collect::<BTreeSet<_>>().into_iter().collect();
        let mut handles = HashMap::new();
        for ids in authors.chunks(50) {
            for a in self.s.call(|c, t| c.@@ll_athletes_get_many(«t, ids»))? {
                handles.insert(a.id, a.handle);
            }
        }
        let mut out = Vec::new();
        let (mut replied, mut removed) = (0, 0);
        for (workout, ks) in &threads {
            let want: Vec<(String, i64)> =
                ks.iter().filter(|k| k.author != me).map(|k| (format!("thanks @{} re #{}", handles[&k.author], k.id), k.id)).collect();
            let mut kept = HashSet::new();
            for k in ks.iter().filter(|k| k.author == me && k.text.starts_with("thanks @")) {
                if want.iter().any(|(text, _)| *text == k.text) && kept.insert(k.text.as_str()) {
                    continue;
                }
                self.s.call(|c, t| c.@@ll_comment_delete(«t, k.id»))?;
                removed += 1;
                out.push(format!("removed {}", k.id));
            }
            for (text, target) in &want {
                if kept.contains(text.as_str()) {
                    continue;
                }
                let id = self.reply(*workout, text)?;
                replied += 1;
                out.push(format!("reply {id} to {target}"));
            }
        }
        out.push(format!("{head}: {replied} replied, {removed} removed"));
        Ok(out)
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
    let mut th = Thanker { s, me };
    let mut out = Vec::new();
    for line in lines {
        let f: Vec<&str> = line.split_whitespace().collect();
        if let ["thank", first, last] = f.as_slice() {
            out.extend(th.thank(first.parse().unwrap(), last.parse().unwrap()).unwrap());
        }
    }
    let text: String = out.iter().map(|x| format!("{x}\n")).collect();
    io::stdout().write_all(text.as_bytes()).unwrap();
}
