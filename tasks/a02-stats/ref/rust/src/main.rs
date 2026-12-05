use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut it = s.split_ascii_whitespace().map(|t| t.parse::<i64>().unwrap());
    let mut out = String::new();
    let n = it.next().unwrap();
    let xs: Vec<i64> = it.collect();
    let s: i64 = xs.iter().sum();
    let r = (200 * s.abs() + n) / (2 * n);
    let sign = if s < 0 && r > 0 { "-" } else { "" };
    let (mn, mx) = (xs.iter().min().unwrap(), xs.iter().max().unwrap());
    writeln!(out, "sum {s}\nmin {mn}\nmax {mx}\nmean {sign}{}.{:02}", r / 100, r % 100).unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
