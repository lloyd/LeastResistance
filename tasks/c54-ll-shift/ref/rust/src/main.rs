mod liftlog;

use liftlog::{Client, Error, Workout};
use std::collections::{BTreeMap, BTreeSet};
use std::io::{self, Read, Write};

const MAX_DAY: i64 = 100000;

struct Editor {
    client: Client,
    token: String,
    me: i64,
}

impl Editor {
    fn workouts(&mut self, first: i64, last: i64) -> Result<Vec<Workout>, Error> {
        let mut items = Vec::new();
        let mut cursor = String::new();
        loop {
            let (page, next) = self.client.@@ll_workouts_list(«&self.token, self.me, first, last, &cursor, 50»)?;
            items.extend(page);
            if next.is_empty() {
                return Ok(items);
            }
            cursor = next;
        }
    }

    fn shift(&mut self, first: i64, last: i64, n: i64) -> Result<Vec<String>, Error> {
        let head = format!("shift {first} {last} {n}");
        let mut todo = match self.workouts(first, last) {
            Ok(w) => w,
            Err(Error::Invalid(_)) => return Ok(vec![format!("{head}: bad range")]),
            Err(e) => return Err(e),
        };
        // Where each workout that could clash is now: those being moved and
        // those already on a day they could move to.
        let mut at: BTreeMap<i64, (i64, String)> = todo.iter().map(|w| (w.id, (w.day, w.title.clone()))).collect();
        let (lo, hi) = ((first + n).max(0), (last + n).min(MAX_DAY));
        if lo <= hi {
            at.extend(self.workouts(lo, hi)?.into_iter().map(|w| (w.id, (w.day, w.title))));
        }
        todo.sort_by_key(|w| (w.day, w.id));
        if n > 0 {
            todo.reverse();
        }
        let mut out = Vec::new();
        let mut moved = 0;
        for w in &todo {
            let to = w.day + n;
            if !(0..=MAX_DAY).contains(&to) {
                out.push(format!("kept {}: bad day", w.id));
                continue;
            }
            if let Some((k, _)) = at.iter().find(|(k, (day, title))| **k != w.id && *day == to && *title == w.title) {
                out.push(format!("kept {}: clash with {k}", w.id));
                continue;
            }
            self.client.@@ll_workout_move(«&self.token, w.id, to»)?;
            at.insert(w.id, (to, w.title.clone()));
            moved += 1;
            out.push(format!("moved {} {} to {to}", w.id, w.day));
        }
        out.push(format!("{head}: {moved} moved, {} kept", todo.len() - moved));
        Ok(out)
    }

    fn tags(&mut self, key: &str, tags: &[&str]) -> Result<String, Error> {
        let (token, me) = (self.token.as_str(), self.me);
        let w = match self.client.@@ll_workout_find(«token, me, key») {
            Ok(w) => w,
            Err(Error::NotFound(_) | Error::Invalid(_)) => return Ok(format!("{key}: no such workout")),
            Err(e) => return Err(e),
        };
        let want: BTreeSet<&str> = tags.iter().copied().collect();
        if want.len() > 8 {
            return Ok(format!("{key}: too many tags"));
        }
        let have: BTreeSet<String> = self.client.@@ll_workout_tags(«token, w.id»)?.into_iter().collect();
        let mut changes = Vec::new();
        // Removing first keeps the workout under its limit of 8 tags.
        for t in have.iter().filter(|t| !want.contains(t.as_str())) {
            self.client.@@ll_workout_untag(«token, w.id, t»)?;
            changes.push(format!("-{t}"));
        }
        for t in want.iter().filter(|t| !have.contains(**t)) {
            self.client.@@ll_workout_tag(«token, w.id, t»)?;
            changes.push(format!("+{t}"));
        }
        if changes.is_empty() {
            return Ok(format!("{key}: unchanged"));
        }
        Ok(format!("{key}: {}", changes.join(" ")))
    }

    fn retag(&mut self, old: &str, new: &str) -> Result<String, Error> {
        let (token, me) = (self.token.as_str(), self.me);
        // Read them all first: untagging shrinks the list under its cursors.
        let mut tagged = Vec::new();
        let mut cursor = String::new();
        loop {
            let (page, next) = self.client.@@ll_workouts_tagged(«token, me, old, &cursor, 50»)?;
            tagged.extend(page);
            if next.is_empty() {
                break;
            }
            cursor = next;
        }
        for w in &tagged {
            self.client.@@ll_workout_untag(«token, w.id, old»)?;
            match self.client.@@ll_workout_tag(«token, w.id, new») {
                Ok(()) | Err(Error::Conflict(_)) => {}
                Err(e) => return Err(e),
            }
        }
        Ok(format!("retag {old} {new}: {} workouts", tagged.len()))
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines();
    let head: Vec<&str> = lines.next().unwrap().split_whitespace().collect();
    let mut client = liftlog::connect();
    let token = match client.@@ll_login(«head[1], head[2]») {
        Ok(t) => t,
        Err(Error::Denied(_)) => {
            println!("login denied");
            return;
        }
        Err(e) => panic!("{e}"),
    };
    let me = client.@@ll_whoami(«&token»).unwrap();
    let mut ed = Editor { client, token, me };
    let mut out = Vec::new();
    for line in lines {
        let f: Vec<&str> = line.split_whitespace().collect();
        match f.as_slice() {
            ["shift", first, last, n] => out.extend(ed.shift(first.parse().unwrap(), last.parse().unwrap(), n.parse().unwrap()).unwrap()),
            ["tags", key, tags @ ..] => out.push(ed.tags(key, tags).unwrap()),
            ["retag", old, new] => out.push(ed.retag(old, new).unwrap()),
            _ => {}
        }
    }
    let text: String = out.iter().map(|x| format!("{x}\n")).collect();
    io::stdout().write_all(text.as_bytes()).unwrap();
}
