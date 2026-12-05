use std::fmt::Write as _;
use std::io::{self, Read, Write};

const MAX_LEVEL: usize = 8;

struct Node {
    key: i64,
    next: Vec<usize>,
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut lines = s.lines();
    let mut state: u64 = lines.next().unwrap().split(' ').next().unwrap().parse().unwrap();
    let mut draw = || {
        state = state.wrapping_add(0x9E3779B97F4A7C15);
        let mut z = state;
        z = (z ^ (z >> 30)).wrapping_mul(0xBF58476D1CE4E5B9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94D049BB133111EB);
        z ^ (z >> 31)
    };
    // Node 0 is the head; a link to 0 marks the end of a list.
    let mut nodes = vec![Node { key: 0, next: vec![0; MAX_LEVEL] }];
    let mut out = String::new();
    for line in lines {
        let mut parts = line.split(' ');
        let op = parts.next().unwrap();
        if op == "dump" {
            let h = (0..MAX_LEVEL).rev().find(|&lv| nodes[0].next[lv] != 0).map_or(0, |lv| lv + 1);
            if h == 0 {
                out.push_str("empty\n");
            }
            for lv in (0..h).rev() {
                write!(out, "L{}:", lv + 1).unwrap();
                let mut x = nodes[0].next[lv];
                while x != 0 {
                    write!(out, " {}", nodes[x].key).unwrap();
                    x = nodes[x].next[lv];
                }
                out.push('\n');
            }
            continue;
        }
        let k: i64 = parts.next().unwrap().parse().unwrap();
        let mut upd = [0; MAX_LEVEL];
        let (mut x, mut steps) = (0, 0);
        // Levels above the height are empty, so walking them adds no moves.
        for lv in (0..MAX_LEVEL).rev() {
            loop {
                let n = nodes[x].next[lv];
                if n == 0 || nodes[n].key >= k {
                    break;
                }
                x = n;
                steps += 1;
            }
            upd[lv] = x;
        }
        let y = nodes[x].next[0];
        let found = y != 0 && nodes[y].key == k;
        match op {
            "search" => writeln!(out, "{} {steps}", if found { "yes" } else { "no" }).unwrap(),
            "insert" if !found => {
                let mut level = 1;
                while level < MAX_LEVEL && draw() >> 63 == 1 {
                    level += 1;
                }
                let y = nodes.len();
                let next = (0..level).map(|lv| nodes[upd[lv]].next[lv]).collect();
                nodes.push(Node { key: k, next });
                for (lv, &u) in upd.iter().enumerate().take(level) {
                    nodes[u].next[lv] = y;
                }
            }
            "delete" if found => {
                for lv in 0..nodes[y].next.len() {
                    nodes[upd[lv]].next[lv] = nodes[y].next[lv];
                }
            }
            _ => {}
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
