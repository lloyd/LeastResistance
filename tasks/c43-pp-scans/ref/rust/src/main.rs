mod parcelpost;

use parcelpost::Error;
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const ORDER: [&str; 8] = ["created", "labeled", "in_transit", "out_for_delivery", "delivered", "held", "lost", "cancelled"];

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = parcelpost::connect();
    let mut out = String::new();
    let mut found: HashMap<String, String> = HashMap::new();
    let mut status: HashMap<String, String> = HashMap::new();
    let mut touched: Vec<String> = Vec::new();

    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        if f.is_empty() {
            continue;
        }
        let t = f[0];
        if !found.contains_key(t) {
            let p = match client.@@pp_find_tracking(«t») {
                Ok(p) => p,
                Err(Error::Invalid(_)) => "invalid".to_string(),
                Err(Error::NotFound(_)) => "unknown".to_string(),
                Err(e) => panic!("{e}"),
            };
            found.insert(t.to_string(), p);
        }
        let p = found[t].clone();
        if p == "invalid" || p == "unknown" {
            writeln!(out, "{t} {p}").unwrap();
            continue;
        }
        if !touched.contains(&p) {
            touched.push(p.clone());
        }
        let pp = p.as_str();
        let result = match f[1] {
            "scan" => client.@@pp_scan(«pp, f[2], f[3]»),
            "hold" => client.@@pp_hold(«pp, f[2]»).map(|()| "held".to_string()),
            _ => client.@@pp_release(«pp»),
        };
        match result {
            Ok(now) => {
                writeln!(out, "{t} {now}").unwrap();
                status.insert(p, now);
            }
            Err(Error::Illegal(_)) => writeln!(out, "{t} rejected").unwrap(),
            Err(Error::Invalid(_)) => writeln!(out, "{t} invalid").unwrap(),
            Err(e) => panic!("{e}"),
        }
    }
    for p in &touched {
        if !status.contains_key(p) {
            let pp = p.as_str();
            let s = client.@@pp_parcel_status(«pp»).unwrap();
            status.insert(p.clone(), s);
        }
    }
    writeln!(out, "summary {}", touched.len()).unwrap();
    for s in ORDER {
        let n = touched.iter().filter(|p| status[p.as_str()] == s).count();
        if n > 0 {
            writeln!(out, "  {s} {n}").unwrap();
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
