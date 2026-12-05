mod kvtape;

use kvtape::Error;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines().filter(|l| !l.trim().is_empty());
    let tape = lines.next().unwrap().split_whitespace().nth(1).unwrap().to_string();
    let tape = tape.as_str();
    let mut client = kvtape::connect();
    let mut out = String::new();

    match client.@@open(«tape») {
        Ok(()) => {}
        Err(Error::NotFound(_)) => {
            client.@@create(«tape»).unwrap();
            writeln!(out, "created {tape}").unwrap();
        }
        Err(e) => panic!("{e}"),
    }

    for line in lines {
        let f: Vec<&str> = line.split_whitespace().collect();
        let result: Result<String, Error> = match f[0] {
            "set" => client.@@put(«tape, f[1], f[2].parse().unwrap()»).map(|o| o.to_string()),
            "get" => client.@@get(«tape, f[1]»).map(|v| v.to_string()),
            "del" => client.@@remove(«tape, f[1]»).map(|o| o.to_string()),
            "has" => client.@@contains(«tape, f[1]»).map(|b| if b { "yes" } else { "no" }.to_string()),
            "count" => client.@@size(«tape»).map(|n| n.to_string()),
            "list" => list(&mut client, tape, f.get(1).copied().unwrap_or("")),
            "compact" => client.@@compact(«tape»).map(|n| format!("dropped {n}")),
            _ => continue,
        };
        match result {
            Ok(text) => writeln!(out, "{text}").unwrap(),
            Err(Error::NotFound(_)) => out.push_str("missing\n"),
            Err(Error::Invalid(_)) => out.push_str("invalid\n"),
            Err(e) => panic!("{e}"),
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}

fn list(client: &mut kvtape::Client, tape: &str, prefix: &str) -> Result<String, Error> {
    let mut text = String::new();
    let mut after = String::new();
    let mut n = 0;
    loop {
        let page = client.@@scan(«tape, prefix, &after, 100»)?;
        for (k, v) in &page {
            writeln!(text, "{k} {v}").unwrap();
        }
        n += page.len();
        if page.len() < 100 {
            break;
        }
        after = page[page.len() - 1].0.clone();
    }
    write!(text, "listed {n}").unwrap();
    Ok(text)
}
