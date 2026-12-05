mod kvtape;

use kvtape::Error;
use std::collections::BTreeMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines().filter(|l| !l.trim().is_empty());
    let mut client = kvtape::connect();
    let mut out = String::new();

    let mut tapes = Vec::new();
    for name in lines.next().unwrap().split_whitespace().skip(1) {
        match client.@@open(«name») {
            Ok(()) => tapes.push(name),
            Err(Error::NotFound(_)) => writeln!(out, "{name} missing").unwrap(),
            Err(Error::Invalid(_)) => writeln!(out, "{name} invalid").unwrap(),
            Err(e) => panic!("{e}"),
        }
    }

    for line in lines {
        let prefix = line.split_whitespace().nth(1).unwrap_or("");
        let mut totals: BTreeMap<String, (i64, i64)> = BTreeMap::new();
        for &tape in &tapes {
            let mut after = String::new();
            loop {
                let page = client.@@scan(«tape, prefix, &after, 100»).unwrap();
                for (k, v) in &page {
                    let t = totals.entry(k.clone()).or_default();
                    t.0 += v;
                    t.1 += 1;
                }
                if page.len() < 100 {
                    break;
                }
                after = page[page.len() - 1].0.clone();
            }
        }
        let mut grand = 0;
        for (k, (s, n)) in &totals {
            writeln!(out, "{k} {s} {n}").unwrap();
            grand += s;
        }
        writeln!(out, "matched {} total {grand}", totals.len()).unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
