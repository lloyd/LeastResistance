use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let s = input.split_whitespace().nth(1).unwrap().as_bytes();
    let n = s.len();
    let mut sa: Vec<usize> = (0..n).collect();
    let mut rank: Vec<usize> = s.iter().map(|&c| c as usize).collect();
    let mut k = 1;
    loop {
        // Byte values reach 122, so the multiplier must exceed both n and 123.
        let key: Vec<usize> = (0..n)
            .map(|i| rank[i] * (n + 128) + if i + k < n { rank[i + k] + 1 } else { 0 })
            .collect();
        sa.sort_unstable_by_key(|&i| key[i]);
        rank[sa[0]] = 0;
        for i in 1..n {
            rank[sa[i]] = rank[sa[i - 1]] + usize::from(key[sa[i]] != key[sa[i - 1]]);
        }
        if rank[sa[n - 1]] == n - 1 {
            break;
        }
        k *= 2;
    }
    let mut lcp = vec![0; n];
    let mut h = 0;
    for i in 0..n {
        if rank[i] == 0 {
            h = 0;
            continue;
        }
        let j = sa[rank[i] - 1];
        while i + h < n && j + h < n && s[i + h] == s[j + h] {
            h += 1;
        }
        lcp[rank[i]] = h;
        h = h.saturating_sub(1);
    }
    let mut out = String::new();
    writeln!(out, "{}", n * (n + 1) / 2 - lcp.iter().sum::<usize>()).unwrap();
    for a in [&sa, &lcp] {
        let line: Vec<String> = a.iter().map(|x| x.to_string()).collect();
        writeln!(out, "{}", line.join(" ")).unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
