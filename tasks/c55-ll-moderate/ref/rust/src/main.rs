mod liftlog;

use liftlog::{Client, Error};
use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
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
}

fn words(text: &str) -> impl Iterator<Item = String> + '_ {
    text.split(|ch: char| !ch.is_ascii_alphabetic()).filter(|w| !w.is_empty()).map(|w| w.to_ascii_lowercase())
}

struct Moderator {
    s: Session,
    me: i64,
}

impl Moderator {
    /// Posts a club comment exactly once; count is how many the club had before.
    fn post(&mut self, club: i64, text: &str, count: i64) -> Result<(), Error> {
        loop {
            match self.s.call(|c, t| c.@@ll_comment_post(«t, "club", club, text»)) {
                Err(Error::Retryable(_)) => {
                    // A lost answer still left the comment behind.
                    if self.s.call(|c, t| c.@@ll_comments_count(«t, "club", club»))? > count {
                        return Ok(());
                    }
                }
                r => return r.map(|_| ()),
            }
        }
    }

    fn moderate(&mut self, name: &str, banned: &HashSet<&str>) -> Result<Vec<String>, Error> {
        let me = self.me;
        let club = match self.s.call(|c, t| c.@@ll_club_find(«t, name»)) {
            Ok(club) => club.id,
            Err(Error::NotFound(_) | Error::Invalid(_)) => return Ok(vec![format!("{name}: no such club")]),
            Err(e) => return Err(e),
        };
        let role = match self.s.call(|c, t| c.@@ll_club_role(«t, club, me»)) {
            Ok(r) => r,
            Err(Error::NotFound(_)) => String::new(),
            Err(e) => return Err(e),
        };
        if role != "owner" && role != "admin" {
            return Ok(vec![format!("{name}: not a moderator")]);
        }
        let mut comments = Vec::new();
        let mut cursor = String::new();
        loop {
            let (page, next) = self.s.call(|c, t| c.@@ll_comments_list(«t, "club", club, &cursor, 50»))?;
            comments.extend(page);
            if next.is_empty() {
                break;
            }
            cursor = next;
        }
        let total = comments.len();
        let bad: Vec<_> = comments.into_iter().filter(|k| words(&k.text).any(|w| banned.contains(w.as_str()))).collect();
        let authors: Vec<i64> = bad.iter().map(|k| k.author).collect::<BTreeSet<_>>().into_iter().collect();
        let mut handles = HashMap::new();
        for ids in authors.chunks(50) {
            for a in self.s.call(|c, t| c.@@ll_athletes_get_many(«t, ids»))? {
                handles.insert(a.id, a.handle);
            }
        }
        let mut out = Vec::new();
        let mut strikes: BTreeMap<&str, (i64, usize)> = BTreeMap::new();
        for k in &bad {
            self.s.call(|c, t| c.@@ll_comment_delete(«t, k.id»))?;
            out.push(format!("removed {} by {}", k.id, handles[&k.author]));
            if k.author != me {
                strikes.entry(handles[&k.author].as_str()).or_insert((k.author, 0)).1 += 1;
            }
        }
        let mut count = (total - bad.len()) as i64;
        let (mut warned, mut kicked) = (0, 0);
        for (h, (a, n)) in strikes {
            if n == 1 {
                self.post(club, &format!("@{h} please keep it civil"), count)?;
                count += 1;
                warned += 1;
                out.push(format!("warned {h}"));
                continue;
            }
            match self.s.call(|c, t| c.@@ll_club_kick(«t, club, a»)) {
                Ok(()) => {
                    kicked += 1;
                    out.push(format!("kicked {h}"));
                }
                Err(Error::Denied(_)) => out.push(format!("{h}: may not kick")),
                Err(Error::NotFound(_)) => out.push(format!("{h}: already gone")),
                Err(e) => return Err(e),
            }
        }
        if !bad.is_empty() {
            self.post(club, &format!("Moderated: {} removed", bad.len()), count)?;
        }
        out.push(format!("{name}: {} removed, {warned} warned, {kicked} kicked", bad.len()));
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
    let mut m = Moderator { s, me };
    let mut out = Vec::new();
    for line in lines {
        let f: Vec<&str> = line.split_whitespace().collect();
        if f.len() >= 2 && f[0] == "moderate" {
            let banned: HashSet<&str> = f[2..].iter().copied().collect();
            out.extend(m.moderate(f[1], &banned).unwrap());
        }
    }
    let text: String = out.iter().map(|x| format!("{x}\n")).collect();
    io::stdout().write_all(text.as_bytes()).unwrap();
}
