use std::cmp::Ordering;
use std::io::{self, Read, Write};

enum Val {
    Str(String),
    Int(i64),
    Float(f64),
}

fn convert(typ: char, f: &str) -> Val {
    match typ {
        // String's Ord is bytewise over UTF-8, which is the required order.
        's' => Val::Str(f.to_string()),
        'i' => Val::Str(f.to_ascii_lowercase()),
        'n' => Val::Int(f.parse().unwrap()),
        'f' => Val::Float(f.parse().unwrap()),
        _ => Val::Int(f.chars().count() as i64),
    }
}

fn compare(a: &Val, b: &Val) -> Ordering {
    match (a, b) {
        (Val::Str(x), Val::Str(y)) => x.cmp(y),
        (Val::Int(x), Val::Int(y)) => x.cmp(y),
        // No NaN is ever parsed, and partial_cmp treats -0 and 0 as equal.
        (Val::Float(x), Val::Float(y)) => x.partial_cmp(y).unwrap(),
        _ => unreachable!("one key always yields one kind of value"),
    }
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let lines: Vec<&str> = s.split('\n').collect();
    let n: usize = lines[0].parse().unwrap();
    let keys: Vec<(usize, char, bool)> = lines[1]
        .split(',')
        .map(|k| {
            let desc = k.ends_with('-');
            let k = k.trim_end_matches('-');
            let typ = k.chars().last().unwrap();
            (k[..k.len() - 1].parse::<usize>().unwrap() - 1, typ, desc)
        })
        .collect();
    let mut recs: Vec<(&str, Vec<Val>)> = lines[2..2 + n]
        .iter()
        .map(|line| {
            let fields: Vec<&str> = line.split('|').collect();
            (*line, keys.iter().map(|&(col, typ, _)| convert(typ, fields[col])).collect())
        })
        .collect();
    // sort_by is stable, so records equal under every key keep their input order.
    recs.sort_by(|a, b| {
        for (j, &(_, _, desc)) in keys.iter().enumerate() {
            let o = compare(&a.1[j], &b.1[j]);
            if o != Ordering::Equal {
                return if desc { o.reverse() } else { o };
            }
        }
        Ordering::Equal
    });
    let mut out = String::new();
    for (line, _) in &recs {
        out += line;
        out.push('\n');
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
