use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let it = s.split_ascii_whitespace().map(|t| t.parse::<i64>().unwrap());
    let mut out = String::new();
    const N: usize = 2_000_100;
    let mut comp = vec![false; N];
    let mut cnt = vec![0; N];
    let mut primes = vec![];
    for i in 2..N {
        if !comp[i] {
            primes.push(i);
            for j in (i * i..N).step_by(i) {
                comp[j] = true;
            }
        }
        cnt[i] = primes.len();
    }
    for n in it.skip(1) {
        let c = cnt[n as usize];
        writeln!(out, "{c} {}", primes[c] - primes[c - 1]).unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
