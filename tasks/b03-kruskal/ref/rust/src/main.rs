use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn find(parent: &mut [usize], mut x: usize) -> usize {
    let mut r = x;
    while parent[r] != r {
        r = parent[r];
    }
    while parent[x] != r {
        x = std::mem::replace(&mut parent[x], r);
    }
    r
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut it = s.split_ascii_whitespace().map(|t| t.parse::<i64>().unwrap());
    let (n, m) = (it.next().unwrap() as usize, it.next().unwrap() as usize);
    let mut edges: Vec<(i64, usize, usize, usize)> = (1..=m)
        .map(|i| {
            let (u, v, w) = (it.next().unwrap(), it.next().unwrap(), it.next().unwrap());
            (w, i, u as usize, v as usize)
        })
        .collect();
    edges.sort_unstable();
    let mut parent: Vec<usize> = (0..=n).collect();
    let mut size = vec![1; n + 1];
    let (mut total, mut chosen) = (0, Vec::new());
    for (w, i, u, v) in edges {
        let (mut a, mut b) = (find(&mut parent, u), find(&mut parent, v));
        if a == b {
            continue;
        }
        if size[a] < size[b] || (size[a] == size[b] && a > b) {
            std::mem::swap(&mut a, &mut b);
        }
        parent[b] = a;
        size[a] += size[b];
        total += w;
        chosen.push(i);
    }
    let mut out = format!("weight {total}\ncomponents {}\nedges", n - chosen.len());
    for i in chosen {
        write!(out, " {i}").unwrap();
    }
    out.push_str("\nparent");
    for p in &parent[1..] {
        write!(out, " {p}").unwrap();
    }
    out.push('\n');
    io::stdout().write_all(out.as_bytes()).unwrap();
}
