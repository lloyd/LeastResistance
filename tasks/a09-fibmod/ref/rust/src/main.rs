use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn fib(n: u64, p: u64) -> (u64, u64) {
    if n == 0 {
        return (0, 1);
    }
    let (a, b) = fib(n >> 1, p);
    let c = a * ((2 * b + p - a) % p) % p;
    let e = (a * a + b * b) % p;
    if n & 1 == 1 { (e, (c + e) % p) } else { (c, e) }
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let v: Vec<u64> = s.split_ascii_whitespace().map(|t| t.parse().unwrap()).collect();
    let mut out = String::new();
    for q in v[1..].chunks(2) {
        writeln!(out, "{}", fib(q[0], q[1]).0).unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
