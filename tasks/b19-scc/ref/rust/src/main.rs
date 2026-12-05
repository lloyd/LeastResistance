use std::cmp::Reverse;
use std::collections::BinaryHeap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut tok = s.split_ascii_whitespace().map(|t| t.parse::<usize>().unwrap());
    let (n, m) = (tok.next().unwrap(), tok.next().unwrap());
    let mut adj = vec![Vec::new(); n + 1];
    for _ in 0..m {
        let (u, v) = (tok.next().unwrap(), tok.next().unwrap());
        adj[u].push(v);
    }
    // Iterative Tarjan: a long path would overflow the call stack.
    let (mut idx, mut low, mut comp, mut it) = (vec![0; n + 1], vec![0; n + 1], vec![0; n + 1], vec![0; n + 1]);
    let mut onstk = vec![false; n + 1];
    let (mut stk, mut cs) = (Vec::new(), Vec::new());
    let (mut counter, mut k) = (0, 0);
    for root in 1..=n {
        if idx[root] != 0 {
            continue;
        }
        counter += 1;
        idx[root] = counter;
        low[root] = counter;
        stk.push(root);
        onstk[root] = true;
        cs.push(root);
        while let Some(&v) = cs.last() {
            if it[v] < adj[v].len() {
                let w = adj[v][it[v]];
                it[v] += 1;
                if idx[w] == 0 {
                    counter += 1;
                    idx[w] = counter;
                    low[w] = counter;
                    stk.push(w);
                    onstk[w] = true;
                    cs.push(w);
                } else if onstk[w] {
                    low[v] = low[v].min(idx[w]);
                }
                continue;
            }
            cs.pop();
            if let Some(&p) = cs.last() {
                low[p] = low[p].min(low[v]);
            }
            if low[v] == idx[v] {
                k += 1;
                while let Some(w) = stk.pop() {
                    onstk[w] = false;
                    comp[w] = k;
                    if w == v {
                        break;
                    }
                }
            }
        }
    }
    let mut members = vec![Vec::new(); k + 1];
    for v in 1..=n {
        members[comp[v]].push(v);
    }
    let (mut cadj, mut stamp, mut deg) = (vec![Vec::new(); k + 1], vec![0; k + 1], vec![0; k + 1]);
    let mut e = 0;
    for a in 1..=k {
        for &u in &members[a] {
            for &v in &adj[u] {
                let b = comp[v];
                if b != a && stamp[b] != a {
                    stamp[b] = a;
                    cadj[a].push(b);
                    deg[b] += 1;
                    e += 1;
                }
            }
        }
    }
    let mut out = format!("{k} {e}\n");
    let mut heap: BinaryHeap<Reverse<usize>> = (1..=k).filter(|&a| deg[a] == 0).map(|a| Reverse(members[a][0])).collect();
    while let Some(Reverse(key)) = heap.pop() {
        let a = comp[key];
        for (j, v) in members[a].iter().enumerate() {
            write!(out, "{}{v}", if j > 0 { " " } else { "" }).unwrap();
        }
        out.push('\n');
        for &b in &cadj[a] {
            deg[b] -= 1;
            if deg[b] == 0 {
                heap.push(Reverse(members[b][0]));
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
