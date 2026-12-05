use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut it = s.split_ascii_whitespace().map(|t| t.parse::<i64>().unwrap());
    let mut out = String::new();
    let n = it.next().unwrap() as usize;
    let mut a: Vec<i64> = it.collect();
    let mut b = vec![0; n];
    let mut inv = 0;
    let mut w = 1;
    while w < n {
        for lo in (0..n).step_by(2 * w) {
            let (mid, hi) = ((lo + w).min(n), (lo + 2 * w).min(n));
            let (mut i, mut j, mut k) = (lo, mid, lo);
            while i < mid && j < hi {
                if a[j] < a[i] {
                    inv += mid - i;
                    b[k] = a[j];
                    j += 1;
                } else {
                    b[k] = a[i];
                    i += 1;
                }
                k += 1;
            }
            b[k..k + mid - i].copy_from_slice(&a[i..mid]);
            k += mid - i;
            b[k..k + hi - j].copy_from_slice(&a[j..hi]);
        }
        std::mem::swap(&mut a, &mut b);
        w *= 2;
    }
    let sorted: Vec<String> = a.iter().map(|x| x.to_string()).collect();
    writeln!(out, "{inv}\n{}", sorted.join(" ")).unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
