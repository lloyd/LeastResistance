use std::cmp::Reverse;
use std::collections::BinaryHeap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const MOD: u64 = 1_000_000_007;

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut it = s.split_ascii_whitespace().map(|t| t.parse::<usize>().unwrap());
    let (n, m, src) = (it.next().unwrap(), it.next().unwrap(), it.next().unwrap());
    let mut adj = vec![Vec::new(); n + 1];
    for _ in 0..m {
        let (u, v, w) = (it.next().unwrap(), it.next().unwrap(), it.next().unwrap() as u64);
        adj[u].push((v, w));
    }
    let mut dist = vec![u64::MAX; n + 1];
    let mut ways = vec![0; n + 1];
    dist[src] = 0;
    ways[src] = 1;
    let mut heap = BinaryHeap::from([Reverse((0, src))]);
    while let Some(Reverse((d, u))) = heap.pop() {
        if d > dist[u] {
            continue;
        }
        for &(v, w) in &adj[u] {
            if d + w < dist[v] {
                dist[v] = d + w;
                ways[v] = ways[u];
                heap.push(Reverse((d + w, v)));
            } else if d + w == dist[v] {
                ways[v] = (ways[v] + ways[u]) % MOD;
            }
        }
    }
    let mut pred = vec![0; n + 1];
    for u in (1..=n).rev() {
        for &(v, w) in &adj[u] {
            if dist[u] != u64::MAX && dist[u] + w == dist[v] {
                pred[v] = u;
            }
        }
    }
    let q = it.next().unwrap();
    let mut out = String::new();
    for x in it.take(q) {
        if dist[x] == u64::MAX {
            out.push_str("unreachable\n");
            continue;
        }
        let mut path = vec![x];
        while *path.last().unwrap() != src {
            path.push(pred[*path.last().unwrap()]);
        }
        write!(out, "{} {}", dist[x], ways[x]).unwrap();
        for v in path.iter().rev() {
            write!(out, " {v}").unwrap();
        }
        out.push('\n');
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
