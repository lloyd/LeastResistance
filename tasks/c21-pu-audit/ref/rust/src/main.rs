mod pulse;

use pulse::{Error, Event};
use std::collections::HashMap;
use std::io::{self, Read, Write};

const PAGE: i64 = 100;

fn count_events(mut read: impl FnMut(i64) -> Result<Vec<Event>, Error>) -> usize {
    let mut after = 0;
    let mut n = 0;
    loop {
        let page = read(after).expect("list");
        n += page.len();
        match page.last() {
            Some(last) if page.len() as i64 == PAGE => after = last.id,
            _ => return n,
        }
    }
}

fn report(client: &mut pulse::Client, on: &HashMap<String, Vec<i64>>, name: &str) -> Vec<String> {
    let kind = match client.@@pu_kind(«name») {
        Ok(kind) => kind,
        Err(Error::NotFound(_)) => return vec![format!("{name} missing")],
        Err(Error::Invalid(_)) => return vec![format!("{name} invalid")],
        Err(e) => panic!("{e}"),
    };
    let mut head = format!("{name} {kind}");
    if kind != "source" {
        head += &format!(" from {}", client.@@pu_parents(«name»).expect("parents").join(" "));
    }
    let mut lines = vec![format!("{head} emitted {}", client.@@pu_emitted(«name»).expect("emitted"))];
    if kind == "source" {
        let mut start = 0;
        loop {
            let page = client.@@pu_scheduled(«name, start, PAGE»).expect("scheduled");
            start += page.len() as i64;
            if (page.len() as i64) < PAGE {
                break;
            }
        }
        lines.push(format!("  scheduled {start}"));
    }
    for &sub in on.get(name).map(Vec::as_slice).unwrap_or_default() {
        let p = count_events(|after| client.@@pu_pending(«sub, after, PAGE»));
        let d = count_events(|after| client.@@pu_dead_letters(«sub, after, PAGE»));
        let b = count_events(|after| client.@@pu_backlog(«sub, after, PAGE»));
        lines.push(format!("  sub {sub} pending {p} dead {d} backlog {b}"));
    }
    lines
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = pulse::connect();
    let mut on: HashMap<String, Vec<i64>> = HashMap::new();
    for sub in client.@@pu_subscriptions().expect("subscriptions") {
        let target = client.@@pu_target(«sub»).expect("target");
        on.entry(target).or_default().push(sub);
    }
    let mut seen: HashMap<String, Vec<String>> = HashMap::new();
    let mut names: Option<Vec<String>> = None;
    let mut out = String::new();
    for line in input.lines() {
        let q = line.trim();
        let list = match q {
            "" => continue,
            "*" => names.get_or_insert_with(|| client.@@pu_streams().expect("streams")).clone(),
            _ => vec![q.to_string()],
        };
        for name in list {
            let lines = seen.entry(name.clone()).or_insert_with(|| report(&mut client, &on, &name));
            for l in lines.iter() {
                out.push_str(l);
                out.push('\n');
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
