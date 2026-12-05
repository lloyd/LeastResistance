use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut it = s.split_ascii_whitespace().map(|t| t.parse::<i64>().unwrap());
    let mut out = String::new();
    let n = it.next().unwrap() as usize;
    let a: Vec<i64> = it.by_ref().take(n).collect();
    let bound = |x: i64, le: bool| {
        let (mut lo, mut hi) = (0, n);
        while lo < hi {
            let m = (lo + hi) / 2;
            if a[m] < x || (le && a[m] == x) {
                lo = m + 1;
            } else {
                hi = m;
            }
        }
        lo
    };
    for x in it.skip(1) {
        writeln!(out, "{} {}", bound(x, false), bound(x, true)).unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
