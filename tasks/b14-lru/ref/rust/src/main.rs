use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

struct Lru {
    keys: Vec<i64>,
    vals: Vec<i64>,
    prv: Vec<usize>,
    nxt: Vec<usize>,
    at: HashMap<i64, usize>,
}

impl Lru {
    fn unlink(&mut self, i: usize) {
        let (p, n) = (self.prv[i], self.nxt[i]);
        self.nxt[p] = n;
        self.prv[n] = p;
    }

    fn push_front(&mut self, i: usize) {
        let n = self.nxt[0];
        self.prv[i] = 0;
        self.nxt[i] = n;
        self.prv[n] = i;
        self.nxt[0] = i;
    }

    fn evict(&mut self, cap: usize, out: &mut String) {
        while self.at.len() > cap {
            let i = self.prv[0];
            self.unlink(i);
            self.at.remove(&self.keys[i]);
            writeln!(out, "evict {} {}", self.keys[i], self.vals[i]).unwrap();
        }
    }
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut lines = s.lines();
    let mut head = lines.next().unwrap().split(' ').map(|x| x.parse::<usize>().unwrap());
    let (mut cap, q) = (head.next().unwrap(), head.next().unwrap());
    // Node 0 is the sentinel: nxt[0] is the most recently used entry, prv[0] the least.
    let mut c = Lru { keys: vec![0], vals: vec![0], prv: vec![0], nxt: vec![0], at: HashMap::new() };
    let mut out = String::new();
    for line in lines.take(q) {
        let f: Vec<&str> = line.split(' ').collect();
        let k: i64 = f.get(1).map_or(0, |x| x.parse().unwrap());
        let v: i64 = f.get(2).map_or(0, |x| x.parse().unwrap());
        match (f[0], c.at.get(&k).copied()) {
            ("put", found) => {
                let i = match found {
                    Some(i) => {
                        c.vals[i] = v;
                        c.unlink(i);
                        i
                    }
                    None => {
                        let i = c.keys.len();
                        c.at.insert(k, i);
                        c.keys.push(k);
                        c.vals.push(v);
                        c.prv.push(0);
                        c.nxt.push(0);
                        i
                    }
                };
                c.push_front(i);
                c.evict(cap, &mut out);
            }
            ("cap", _) => {
                cap = k as usize;
                c.evict(cap, &mut out);
            }
            ("dump", _) => {
                out.push_str("cache:");
                let mut i = c.nxt[0];
                while i != 0 {
                    write!(out, " {}={}", c.keys[i], c.vals[i]).unwrap();
                    i = c.nxt[i];
                }
                out.push('\n');
            }
            (_, None) => out.push_str("miss\n"),
            ("del", Some(i)) => {
                c.unlink(i);
                c.at.remove(&k);
                out.push_str("deleted\n");
            }
            (op, Some(i)) => {
                if op == "add" {
                    c.vals[i] += v;
                }
                if op != "peek" {
                    c.unlink(i);
                    c.push_front(i);
                }
                writeln!(out, "{}", c.vals[i]).unwrap();
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
