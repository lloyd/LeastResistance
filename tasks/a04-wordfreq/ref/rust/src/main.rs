use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let (k, text) = s.split_once('\n').unwrap();
    let text = text.to_ascii_lowercase();
    let mut counts: HashMap<&str, usize> = HashMap::new();
    for w in text.split(|c: char| !c.is_ascii_lowercase()).filter(|w| !w.is_empty()) {
        *counts.entry(w).or_default() += 1;
    }
    let mut v: Vec<_> = counts.into_iter().collect();
    v.sort_by(|a, b| b.1.cmp(&a.1).then(a.0.cmp(b.0)));
    let mut out = String::new();
    for (w, c) in v.iter().take(k.trim().parse().unwrap()) {
        writeln!(out, "{w} {c}").unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
