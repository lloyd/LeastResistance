mod liftlog;

use liftlog::{Client, Error, Page, Record};
use std::collections::{BTreeSet, HashMap, HashSet};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn kg(grams: i64) -> String {
    format!("{}.{:03}", grams / 1000, grams % 1000)
}

/// Every item of a paged list; `fetch` takes a cursor.
fn read_all<T>(mut fetch: impl FnMut(&str) -> Result<Page<T>, Error>) -> Result<Vec<T>, Error> {
    let mut items = Vec::new();
    let mut cursor = String::new();
    loop {
        let (page, next) = fetch(&cursor)?;
        items.extend(page);
        if next.is_empty() {
            return Ok(items);
        }
        cursor = next;
    }
}

fn cheer(
    client: &mut Client,
    token: &str,
    me: i64,
    cheered: &mut HashSet<i64>,
    name: &str,
    day: i64,
    out: &mut String,
) -> Result<(), Error> {
    let club = match client.@@ll_club_find(«token, name») {
        Ok(club) => club,
        Err(Error::NotFound(_) | Error::Invalid(_)) => {
            writeln!(out, "{name}: no such club").unwrap();
            return Ok(());
        }
        Err(e) => return Err(e),
    };
    let members = read_all(|cursor| client.@@ll_club_members(«token, club.id, cursor, 50»))?;
    let others: Vec<i64> = members.iter().map(|m| m.athlete).filter(|&a| a != me).collect();
    if others.len() == members.len() {
        writeln!(out, "{name}: not a member").unwrap();
        return Ok(());
    }
    let mut handles = HashMap::new();
    for ids in others.chunks(50) {
        for a in client.@@ll_athletes_get_many(«token, ids»)? {
            handles.insert(a.id, a.handle);
        }
    }
    let mut todo: Vec<(i64, Option<Vec<Record>>)> = Vec::new();
    for &athlete in &others {
        match read_all(|cursor| client.@@ll_records_since(«token, athlete, day, cursor, 50»)) {
            Ok(records) => {
                let fresh = records.into_iter().filter(|r| !cheered.contains(&r.id)).collect();
                todo.push((athlete, Some(fresh)));
            }
            Err(Error::Denied(_)) => todo.push((athlete, None)),
            Err(e) => return Err(e),
        }
    }
    let wanted: Vec<i64> =
        todo.iter().filter_map(|(_, rs)| rs.as_ref()).flatten().map(|r| r.exercise).collect::<BTreeSet<_>>().into_iter().collect();
    let mut names = HashMap::new();
    for ids in wanted.chunks(50) {
        for e in client.@@ll_exercises_get_many(«token, ids»)? {
            names.insert(e.id, e.name);
        }
    }
    let mut posted = 0;
    for (athlete, records) in &todo {
        let handle = &handles[athlete];
        let Some(records) = records else {
            writeln!(out, "{handle} private").unwrap();
            continue;
        };
        for r in records {
            let exercise = &names[&r.exercise];
            let text = format!("Nice {exercise}: {} kg x {}", kg(r.grams), r.reps);
            client.@@ll_comment_post(«token, "record", r.id, &text»)?;
            cheered.insert(r.id);
            posted += 1;
            writeln!(out, "{handle} {exercise} {} x {}", kg(r.grams), r.reps).unwrap();
        }
    }
    writeln!(out, "{name}: {posted} new").unwrap();
    Ok(())
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines().filter(|l| !l.trim().is_empty());
    let head: Vec<&str> = lines.next().unwrap().split_whitespace().collect();
    let mut client = liftlog::connect();
    let token = match client.@@ll_login(«head[1], head[2]») {
        Ok(token) => token,
        Err(Error::Denied(_)) => {
            println!("login denied");
            return;
        }
        Err(e) => panic!("{e}"),
    };
    let me = client.@@ll_whoami(«&token»).unwrap();
    let mine = read_all(|cursor| client.@@ll_comments_by(«&token, me, cursor, 50»)).unwrap();
    let mut cheered: HashSet<i64> = mine.iter().filter(|k| k.kind == "record").map(|k| k.target).collect();
    let mut out = String::new();
    for line in lines {
        let f: Vec<&str> = line.split_whitespace().collect();
        if f.len() == 3 && f[0] == "cheer" {
            cheer(&mut client, &token, me, &mut cheered, f[1], f[2].parse().unwrap(), &mut out).unwrap();
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
