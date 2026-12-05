mod liftlog;

use liftlog::{Client, Error, Set};
use std::collections::{BTreeMap, BTreeSet, HashMap};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn kg(grams: i64) -> String {
    format!("{}.{:03}", grams / 1000, grams % 1000)
}

#[derive(Default)]
struct Stats {
    workouts: usize,
    sets: usize,
    volume: i64,
    top: Option<Set>,
}

fn digest(client: &mut Client, token: &str, day: i64, out: &mut String) -> Result<(), Error> {
    let mut workouts = Vec::new();
    let mut cursor = String::new();
    loop {
        let (page, next) = client.@@ll_feed(«token, &cursor, 50»)?;
        // The feed runs latest first, so nothing after this page is recent enough.
        let done = next.is_empty() || page.last().is_some_and(|w| w.day < day);
        workouts.extend(page.into_iter().filter(|w| w.day >= day));
        if done {
            break;
        }
        cursor = next;
    }
    let mut all: BTreeMap<i64, Stats> = BTreeMap::new();
    let mut owner = HashMap::new();
    for w in &workouts {
        owner.insert(w.id, w.athlete);
        all.entry(w.athlete).or_default().workouts += 1;
    }
    let busy: Vec<i64> = workouts.iter().filter(|w| w.sets > 0).map(|w| w.id).collect();
    let mut exercise_ids = BTreeSet::new();
    for ids in busy.chunks(20) {
        for s in client.@@ll_sets_for_workouts(«token, ids»)? {
            exercise_ids.insert(s.exercise);
            let st = all.get_mut(&owner[&s.workout]).expect("set of a listed workout");
            st.sets += 1;
            st.volume += s.grams * s.reps;
            let better = st.top.as_ref().is_none_or(|t| (s.grams, s.reps, -s.id) > (t.grams, t.reps, -t.id));
            if better {
                st.top = Some(s);
            }
        }
    }
    let athlete_ids: Vec<i64> = all.keys().copied().collect();
    let mut handles = HashMap::new();
    for ids in athlete_ids.chunks(50) {
        for a in client.@@ll_athletes_get_many(«token, ids»)? {
            handles.insert(a.id, a.handle);
        }
    }
    let exercise_ids: Vec<i64> = exercise_ids.into_iter().collect();
    let mut names = HashMap::new();
    for ids in exercise_ids.chunks(50) {
        for e in client.@@ll_exercises_get_many(«token, ids»)? {
            names.insert(e.id, e.name);
        }
    }
    let mut order: Vec<(&i64, &Stats)> = all.iter().collect();
    order.sort_by(|a, b| b.1.volume.cmp(&a.1.volume).then_with(|| handles[a.0].cmp(&handles[b.0])));
    writeln!(out, "digest {day}: {} workouts from {} athletes", workouts.len(), order.len()).unwrap();
    for (a, st) in order {
        write!(out, "{} {} workouts, {} sets, {} kg", handles[a], st.workouts, st.sets, kg(st.volume)).unwrap();
        if let Some(t) = &st.top {
            write!(out, ", best {} {} x {}", names[&t.exercise], kg(t.grams), t.reps).unwrap();
        }
        out.push('\n');
    }
    Ok(())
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
    let mut out = String::new();
    for line in lines {
        let f: Vec<&str> = line.split_whitespace().collect();
        if let ["digest", day] = f.as_slice() {
            digest(&mut client, &token, day.parse().unwrap(), &mut out).unwrap();
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
