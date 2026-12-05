mod quant;

use quant::Error;
use std::cmp::Ordering;
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = quant::connect();
    let mut dim_of: HashMap<String, String> = HashMap::new();
    let mut factor: HashMap<String, (i64, i64)> = HashMap::new();
    let mut ranked: HashMap<String, Vec<String>> = HashMap::new();
    let mut out = String::new();

    for line in input.split_terminator('\n') {
        let q = match client.@@qu_parse(«line») {
            Ok(q) => q,
            Err(Error::Invalid(_)) => {
                out.push_str("invalid\n");
                continue;
            }
            Err(Error::NotFound(_)) => {
                out.push_str("unknown\n");
                continue;
            }
            Err(e) => panic!("{e}"),
        };
        if !dim_of.contains_key(&q.unit) {
            let d = client.@@qu_dimension_of(«&q.unit»).unwrap();
            dim_of.insert(q.unit.clone(), d);
        }
        let d = dim_of[&q.unit].clone();
        if !ranked.contains_key(&d) {
            let mut names = client.@@qu_units(«&d»).unwrap();
            for n in &names {
                if !factor.contains_key(n) {
                    let f = client.@@qu_factor(«n»).unwrap();
                    factor.insert(n.clone(), f);
                }
            }
            names.sort_by(|a, b| {
                let ((an, ad), (bn, bd)) = (factor[a], factor[b]);
                match (bn * ad).cmp(&(an * bd)) {
                    Ordering::Equal => a.cmp(b),
                    o => o,
                }
            });
            ranked.insert(d.clone(), names);
        }
        for cand in &ranked[&d] {
            match client.@@qu_convert(«&q, cand, "exact"») {
                Ok(r) => {
                    writeln!(out, "{} {}", r.amount, r.unit).unwrap();
                    break;
                }
                Err(Error::Inexact(_)) => {}
                Err(e) => panic!("{e}"),
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
