use std::collections::VecDeque;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const NONE: usize = usize::MAX;

struct Graph {
    head: Vec<usize>,
    to: Vec<usize>,
    nxt: Vec<usize>,
    cap: Vec<i64>,
}

impl Graph {
    fn add(&mut self, a: usize, b: usize, c: i64) {
        self.to.push(b);
        self.cap.push(c);
        self.nxt.push(self.head[a]);
        self.head[a] = self.to.len() - 1;
    }

    fn levels(&self, s: usize) -> Vec<i64> {
        let mut level = vec![-1; self.head.len()];
        level[s] = 0;
        let mut q = VecDeque::from([s]);
        while let Some(u) = q.pop_front() {
            let mut e = self.head[u];
            while e != NONE {
                if self.cap[e] > 0 && level[self.to[e]] < 0 {
                    level[self.to[e]] = level[u] + 1;
                    q.push_back(self.to[e]);
                }
                e = self.nxt[e];
            }
        }
        level
    }
}

fn main() {
    let mut inp = String::new();
    io::stdin().read_to_string(&mut inp).unwrap();
    let mut tok = inp.split_ascii_whitespace().map(|x| x.parse::<usize>().unwrap());
    let (n, m, s, t) = (tok.next().unwrap(), tok.next().unwrap(), tok.next().unwrap(), tok.next().unwrap());
    let mut g = Graph { head: vec![NONE; n + 1], to: Vec::new(), nxt: Vec::new(), cap: Vec::new() };
    let mut ends = Vec::with_capacity(m);
    for _ in 0..m {
        let (u, v, c) = (tok.next().unwrap(), tok.next().unwrap(), tok.next().unwrap() as i64);
        g.add(u, v, c);
        g.add(v, u, 0);
        ends.push((u, v));
    }
    let mut flow = 0;
    let mut level = g.levels(s);
    while level[t] >= 0 {
        let mut it = g.head.clone();
        loop {
            let (mut path, mut u) = (Vec::new(), s);
            while u != t {
                let mut e = it[u];
                while e != NONE && !(g.cap[e] > 0 && level[g.to[e]] == level[u] + 1) {
                    e = g.nxt[e];
                }
                it[u] = e;
                if e != NONE {
                    path.push(e);
                    u = g.to[e];
                } else if let Some(back) = path.pop() {
                    // A dead end can never reach the sink in this phase.
                    level[u] = -1;
                    u = g.to[back ^ 1];
                } else {
                    break;
                }
            }
            if u != t {
                break;
            }
            let f = path.iter().map(|&e| g.cap[e]).min().unwrap();
            for &e in &path {
                g.cap[e] -= f;
                g.cap[e ^ 1] += f;
            }
            flow += f;
        }
        level = g.levels(s);
    }
    let mut out = format!("flow {flow}\nside");
    for v in (1..=n).filter(|&v| level[v] >= 0) {
        write!(out, " {v}").unwrap();
    }
    out.push_str("\ncut");
    for (i, &(u, v)) in ends.iter().enumerate() {
        if level[u] >= 0 && level[v] < 0 {
            write!(out, " {}", i + 1).unwrap();
        }
    }
    out.push('\n');
    io::stdout().write_all(out.as_bytes()).unwrap();
}
