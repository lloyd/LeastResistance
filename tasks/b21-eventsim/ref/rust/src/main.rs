use std::cmp::Reverse;
use std::collections::{BinaryHeap, VecDeque};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn gcd(a: i64, b: i64) -> i64 {
    if b == 0 { a } else { gcd(b, a % b) }
}

fn frac(a: i64, b: i64) -> String {
    let g = gcd(a, b);
    format!("{}/{}", a / g, b / g)
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let v: Vec<u64> = s.split_ascii_whitespace().map(|t| t.parse().unwrap()).collect();
    let (n, c, k, amax, smax, mut state) = (v[0] as usize, v[1] as usize, v[2] as usize, v[3], v[4], v[5]);
    let mut next = || {
        state = state.wrapping_add(0x9E3779B97F4A7C15);
        let mut z = state;
        z = (z ^ (z >> 30)).wrapping_mul(0xBF58476D1CE4E5B9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94D049BB133111EB);
        z ^ (z >> 31)
    };
    let (mut arr, mut svc) = (vec![0i64; n + 2], vec![0i64; n + 2]);
    for i in 1..=n {
        arr[i] = arr[i - 1] + (next() % amax) as i64;
        svc[i] = 1 + (next() % smax) as i64;
    }
    // Server 0 marks an arrival.
    let mut events = BinaryHeap::new();
    let mut seq = 0i64;
    let mut schedule = |events: &mut BinaryHeap<_>, t: i64, i: usize, s: usize| {
        events.push(Reverse((t, seq, i, s)));
        seq += 1;
    };
    let (mut served, mut busy, mut idle) = (vec![0; c + 1], vec![0i64; c + 1], vec![true; c + 1]);
    let mut queue = VecDeque::new();
    let (mut qmax, mut rejected, mut now, mut wait_total, mut wait_max) = (0, 0, 0i64, 0i64, 0i64);
    let mut out = String::new();
    schedule(&mut events, arr[1], 1, 0);
    while let Some(Reverse((t, _, i, s))) = events.pop() {
        now = t;
        let mut begin = None;
        if s == 0 {
            writeln!(out, "{now} arrive {i}").unwrap();
            if i < n {
                schedule(&mut events, arr[i + 1], i + 1, 0);
            }
            if let Some(free) = (1..=c).find(|&j| idle[j]) {
                begin = Some((i, free));
            } else if queue.len() < k {
                queue.push_back(i);
                qmax = qmax.max(queue.len());
                writeln!(out, "{now} queue {i}").unwrap();
            } else {
                rejected += 1;
                writeln!(out, "{now} reject {i}").unwrap();
            }
        } else {
            writeln!(out, "{now} depart {i} {s}").unwrap();
            idle[s] = true;
            begin = queue.pop_front().map(|j| (j, s));
        }
        if let Some((j, s)) = begin {
            writeln!(out, "{now} start {j} {s}").unwrap();
            idle[s] = false;
            served[s] += 1;
            busy[s] += svc[j];
            wait_total += now - arr[j];
            wait_max = wait_max.max(now - arr[j]);
            schedule(&mut events, now + svc[j], j, s);
        }
    }
    let x: i64 = served.iter().sum();
    writeln!(out, "served {x} rejected {rejected}").unwrap();
    writeln!(out, "wait total {wait_total} max {wait_max} mean {}", frac(wait_total, x)).unwrap();
    writeln!(out, "queue max {qmax}\nend {now}").unwrap();
    for s in 1..=c {
        writeln!(out, "server {s} served {} busy {} utilization {}", served[s], busy[s], frac(busy[s], now)).unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
