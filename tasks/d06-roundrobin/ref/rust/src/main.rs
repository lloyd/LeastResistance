use std::collections::VecDeque;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut it = input.split_ascii_whitespace().map(|s| s.parse::<i64>().unwrap());
    let n = it.next().unwrap() as usize;
    let q = it.next().unwrap();
    let mut arrive = Vec::with_capacity(n);
    let mut rem = Vec::with_capacity(n);
    for _ in 0..n {
        arrive.push(it.next().unwrap());
        rem.push(it.next().unwrap());
    }

    let mut queue = VecDeque::with_capacity(n);
    let mut out = String::with_capacity(16 * n);
    let (mut nxt, mut done, mut t) = (0usize, 0usize, 0i64);
    while done < n {
        while nxt < n && arrive[nxt] <= t {
            queue.push_back(nxt);
            nxt += 1;
        }
        let Some(j) = queue.pop_front() else {
            t = arrive[nxt];
            continue;
        };
        let r = q.min(rem[j]);
        t += r;
        rem[j] -= r;
        while nxt < n && arrive[nxt] <= t {
            queue.push_back(nxt);
            nxt += 1;
        }
        if rem[j] > 0 {
            queue.push_back(j);
        } else {
            done += 1;
            writeln!(out, "{} {}", j + 1, t).unwrap();
        }
    }
    io::stdout().lock().write_all(out.as_bytes()).unwrap();
}
