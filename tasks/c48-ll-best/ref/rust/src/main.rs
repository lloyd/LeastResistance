mod liftlog;

use liftlog::{Client, Error};
use std::collections::{BTreeMap, BTreeSet};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn kg(grams: i64) -> String {
    format!("{}.{:03}", grams / 1000, grams % 1000)
}

fn best(client: &mut Client, token: &str, handle: &str, first: i64, last: i64, out: &mut String) -> Result<(), Error> {
    let head = format!("{handle} {first}-{last}:");
    let athlete = match client.@@ll_athlete_find(«token, handle») {
        Ok(a) => a,
        Err(Error::NotFound(_) | Error::Invalid(_)) => {
            writeln!(out, "{head} unknown").unwrap();
            return Ok(());
        }
        Err(e) => return Err(e),
    };
    let mut workouts = Vec::new();
    let mut cursor = String::new();
    loop {
        match client.@@ll_workouts_list(«token, athlete.id, first, last, &cursor, 50») {
            Ok((page, next)) => {
                workouts.extend(page);
                if next.is_empty() {
                    break;
                }
                cursor = next;
            }
            Err(Error::Invalid(_)) => {
                writeln!(out, "{head} bad range").unwrap();
                return Ok(());
            }
            Err(Error::Denied(_)) => {
                writeln!(out, "{head} private").unwrap();
                return Ok(());
            }
            Err(e) => return Err(e),
        }
    }
    let busy: Vec<i64> = workouts.iter().filter(|w| w.sets > 0).map(|w| w.id).collect();
    let mut sets = Vec::new();
    for ids in busy.chunks(20) {
        sets.extend(client.@@ll_sets_for_workouts(«token, ids»)?);
    }
    let exercise_ids: Vec<i64> = sets.iter().map(|s| s.exercise).collect::<BTreeSet<_>>().into_iter().collect();
    let mut names = BTreeMap::new();
    for ids in exercise_ids.chunks(50) {
        for e in client.@@ll_exercises_get_many(«token, ids»)? {
            names.insert(e.id, e.name);
        }
    }
    let mut tops: BTreeMap<&str, (i64, i64, usize)> = BTreeMap::new();
    let mut volume = 0;
    for s in &sets {
        let t = tops.entry(names[&s.exercise].as_str()).or_insert((-1, 0, 0));
        if (s.grams, s.reps) > (t.0, t.1) {
            t.0 = s.grams;
            t.1 = s.reps;
        }
        t.2 += 1;
        volume += s.grams * s.reps;
    }
    writeln!(out, "{head} {} workouts, {} sets, {} kg", workouts.len(), sets.len(), kg(volume)).unwrap();
    for (name, (grams, reps, n)) in tops {
        writeln!(out, "- {name} {} x {reps}, {n} sets", kg(grams)).unwrap();
    }
    Ok(())
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines().filter(|l| !l.trim().is_empty());
    let head: Vec<&str> = lines.next().unwrap().split_whitespace().collect();
    let mut client = liftlog::connect();
    let mut out = String::new();
    match client.@@ll_login(«head[1], head[2]») {
        Ok(token) => {
            for line in lines {
                let f: Vec<&str> = line.split_whitespace().collect();
                if f.len() == 4 && f[0] == "best" {
                    let (first, last) = (f[2].parse().unwrap(), f[3].parse().unwrap());
                    best(&mut client, &token, f[1], first, last, &mut out).unwrap();
                }
            }
        }
        Err(Error::Denied(_)) => out.push_str("login denied\n"),
        Err(e) => panic!("{e}"),
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
