mod kvtape;

use kvtape::Error;
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn read_all(client: &mut kvtape::Client, tape: &str, prefix: &str) -> Result<Vec<(String, i64)>, Error> {
    let mut rows = Vec::new();
    let mut after = String::new();
    loop {
        let page = client.@@scan(«tape, prefix, &after, 100»)?;
        let full = page.len() == 100;
        rows.extend(page);
        if !full {
            return Ok(rows);
        }
        after = rows[rows.len() - 1].0.clone();
    }
}

fn merged(rule: &str, cur: i64, src: i64) -> i64 {
    match rule {
        "keep" => cur,
        "take" => src,
        "sum" => cur + src,
        _ => cur.max(src),
    }
}

fn job(client: &mut kvtape::Client, f: &[&str], out: &mut String) {
    let (cmd, src, dst, rule) = (f[0], f[1], f[2], f[3]);
    let prefix = f.get(4).copied().unwrap_or("");
    let rows = match read_all(client, src, prefix) {
        Ok(rows) => rows,
        Err(Error::NotFound(_)) => return writeln!(out, "{src} missing").unwrap(),
        Err(Error::Invalid(_)) => return writeln!(out, "{src} invalid").unwrap(),
        Err(e) => panic!("{e}"),
    };
    let have: HashMap<String, i64> = match read_all(client, dst, prefix) {
        Ok(got) => got.into_iter().collect(),
        Err(Error::NotFound(_)) => {
            client.@@create(«dst»).unwrap();
            writeln!(out, "created {dst}").unwrap();
            HashMap::new()
        }
        Err(Error::Invalid(_)) => return writeln!(out, "{dst} invalid").unwrap(),
        Err(e) => panic!("{e}"),
    };
    let (mut added, mut updated, mut same) = (0, 0, 0);
    let mut taken = Vec::new();
    for (k, v) in &rows {
        match have.get(k) {
            None => {
                client.@@put(«dst, k, *v»).unwrap();
                added += 1;
            }
            Some(&cur) => {
                let next = merged(rule, cur, *v);
                if next == cur {
                    same += 1;
                } else {
                    match client.@@put(«dst, k, next») {
                        Ok(_) => updated += 1,
                        Err(Error::Invalid(_)) => continue,
                        Err(e) => panic!("{e}"),
                    }
                }
            }
        }
        taken.push(k.as_str());
    }
    let dropped = if added + updated > 0 { client.@@compact(«dst»).unwrap() } else { 0 };
    write!(
        out,
        "{cmd} {src} {dst} added {added} updated {updated} unchanged {same} rejected {} dropped {dropped}",
        rows.len() - taken.len()
    )
    .unwrap();
    if cmd == "drain" {
        for k in &taken {
            client.@@remove(«src, k»).unwrap();
        }
        let cleared = if taken.is_empty() { 0 } else { client.@@compact(«src»).unwrap() };
        write!(out, " cleared {cleared}").unwrap();
    }
    out.push('\n');
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = kvtape::connect();
    let mut out = String::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        if !f.is_empty() {
            job(&mut client, &f, &mut out);
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
