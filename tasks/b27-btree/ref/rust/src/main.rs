use std::fmt::Write as _;
use std::io::{self, Read, Write};

#[derive(Default)]
struct Node {
    keys: Vec<i64>,
    kids: Vec<Node>,
}

impl Node {
    fn below(&self, k: i64) -> usize {
        self.keys.partition_point(|&x| x < k)
    }

    fn contains(&self, k: i64) -> bool {
        let mut x = self;
        loop {
            let i = x.below(k);
            if x.keys.get(i) == Some(&k) {
                return true;
            }
            match x.kids.get(i) {
                Some(c) => x = c,
                None => return false,
            }
        }
    }

    fn split(&mut self, j: usize, t: usize) {
        let c = &mut self.kids[j];
        let r = Node { keys: c.keys.split_off(t), kids: if c.kids.is_empty() { vec![] } else { c.kids.split_off(t) } };
        let mid = c.keys.pop().unwrap();
        self.keys.insert(j, mid);
        self.kids.insert(j + 1, r);
    }

    fn merge(&mut self, j: usize) {
        let b = self.kids.remove(j + 1);
        let sep = self.keys.remove(j);
        let a = &mut self.kids[j];
        a.keys.push(sep);
        a.keys.extend(b.keys);
        a.kids.extend(b.kids);
    }
}

fn insert(root: &mut Node, k: i64, t: usize) {
    if root.keys.len() == 2 * t - 1 {
        let old = std::mem::take(root);
        root.kids.push(old);
        root.split(0, t);
    }
    let mut x = root;
    while !x.kids.is_empty() {
        let mut j = x.below(k);
        if x.kids[j].keys.len() == 2 * t - 1 {
            x.split(j, t);
            if k > x.keys[j] {
                j += 1;
            }
        }
        x = &mut x.kids[j];
    }
    let j = x.below(k);
    x.keys.insert(j, k);
}

fn remove(root: &mut Node, mut k: i64, t: usize) {
    let mut x = &mut *root;
    loop {
        let mut j = x.below(k);
        if x.keys.get(j) == Some(&k) {
            if x.kids.is_empty() {
                x.keys.remove(j);
                break;
            }
            if x.kids[j].keys.len() >= t {
                let mut w = &x.kids[j];
                while let Some(c) = w.kids.last() {
                    w = c;
                }
                k = *w.keys.last().unwrap();
                x.keys[j] = k;
            } else if x.kids[j + 1].keys.len() >= t {
                let mut w = &x.kids[j + 1];
                while let Some(c) = w.kids.first() {
                    w = c;
                }
                k = w.keys[0];
                x.keys[j] = k;
                j += 1;
            } else {
                x.merge(j);
            }
        } else if x.kids[j].keys.len() == t - 1 {
            let has_right = j < x.keys.len();
            if j > 0 && x.kids[j - 1].keys.len() >= t {
                let l = &mut x.kids[j - 1];
                let (lk, lc) = (l.keys.pop().unwrap(), l.kids.pop());
                let sep = std::mem::replace(&mut x.keys[j - 1], lk);
                let c = &mut x.kids[j];
                c.keys.insert(0, sep);
                c.kids.splice(0..0, lc);
            } else if has_right && x.kids[j + 1].keys.len() >= t {
                let r = &mut x.kids[j + 1];
                let rk = r.keys.remove(0);
                let rc = if r.kids.is_empty() { None } else { Some(r.kids.remove(0)) };
                let sep = std::mem::replace(&mut x.keys[j], rk);
                let c = &mut x.kids[j];
                c.keys.push(sep);
                c.kids.extend(rc);
            } else if has_right {
                x.merge(j);
            } else {
                j -= 1;
                x.merge(j);
            }
        }
        x = &mut x.kids[j];
    }
    if root.keys.is_empty() && !root.kids.is_empty() {
        *root = root.kids.pop().unwrap();
    }
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut lines = s.lines();
    let t: usize = lines.next().unwrap().split(' ').next().unwrap().parse().unwrap();
    let mut root = Node::default();
    let mut out = String::new();
    for line in lines {
        let mut parts = line.split(' ');
        let op = parts.next().unwrap();
        if op == "dump" {
            let mut st = vec![&root];
            let mut first = true;
            while let Some(x) = st.pop() {
                out.push_str(if first { "[" } else { " [" });
                first = false;
                for (i, k) in x.keys.iter().enumerate() {
                    write!(out, "{}{k}", if i > 0 { " " } else { "" }).unwrap();
                }
                out.push(']');
                st.extend(x.kids.iter().rev());
            }
            out.push('\n');
            continue;
        }
        let k: i64 = parts.next().unwrap().parse().unwrap();
        match op {
            "find" => out.push_str(if root.contains(k) { "yes\n" } else { "no\n" }),
            "insert" if !root.contains(k) => insert(&mut root, k, t),
            "delete" if root.contains(k) => remove(&mut root, k, t),
            _ => {}
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
