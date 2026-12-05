use std::fmt::Write as _;
use std::io::{self, Read, Write};

struct SegTree {
    sum: Vec<i64>,
    min: Vec<i64>,
    tag: Vec<i64>,
    is_set: Vec<bool>,
}

impl SegTree {
    fn new(a: &[i64]) -> Self {
        let m = 4 * a.len();
        let mut t = SegTree { sum: vec![0; m], min: vec![0; m], tag: vec![0; m], is_set: vec![false; m] };
        t.build(1, 0, a.len() - 1, a);
        t
    }

    fn pull(&mut self, k: usize) {
        self.sum[k] = self.sum[2 * k] + self.sum[2 * k + 1];
        self.min[k] = self.min[2 * k].min(self.min[2 * k + 1]);
    }

    fn build(&mut self, k: usize, lo: usize, hi: usize, a: &[i64]) {
        if lo == hi {
            self.sum[k] = a[lo];
            self.min[k] = a[lo];
            return;
        }
        let mid = (lo + hi) / 2;
        self.build(2 * k, lo, mid, a);
        self.build(2 * k + 1, mid + 1, hi, a);
        self.pull(k);
    }

    fn apply(&mut self, k: usize, len: usize, set: bool, v: i64) {
        if set {
            self.sum[k] = v * len as i64;
            self.min[k] = v;
            self.tag[k] = v;
            self.is_set[k] = true;
        } else {
            self.sum[k] += v * len as i64;
            self.min[k] += v;
            self.tag[k] += v;
        }
    }

    fn push(&mut self, k: usize, lo: usize, mid: usize, hi: usize) {
        if self.is_set[k] || self.tag[k] != 0 {
            self.apply(2 * k, mid - lo + 1, self.is_set[k], self.tag[k]);
            self.apply(2 * k + 1, hi - mid, self.is_set[k], self.tag[k]);
            self.is_set[k] = false;
            self.tag[k] = 0;
        }
    }

    #[allow(clippy::too_many_arguments)]
    fn update(&mut self, k: usize, lo: usize, hi: usize, l: usize, r: usize, set: bool, v: i64) {
        if r < lo || hi < l {
            return;
        }
        if l <= lo && hi <= r {
            return self.apply(k, hi - lo + 1, set, v);
        }
        let mid = (lo + hi) / 2;
        self.push(k, lo, mid, hi);
        self.update(2 * k, lo, mid, l, r, set, v);
        self.update(2 * k + 1, mid + 1, hi, l, r, set, v);
        self.pull(k);
    }

    fn query(&mut self, k: usize, lo: usize, hi: usize, l: usize, r: usize) -> (i64, i64) {
        if r < lo || hi < l {
            return (0, i64::MAX);
        }
        if l <= lo && hi <= r {
            return (self.sum[k], self.min[k]);
        }
        let mid = (lo + hi) / 2;
        self.push(k, lo, mid, hi);
        let (s1, m1) = self.query(2 * k, lo, mid, l, r);
        let (s2, m2) = self.query(2 * k + 1, mid + 1, hi, l, r);
        (s1 + s2, m1.min(m2))
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines();
    lines.next();
    let a: Vec<i64> = lines.next().unwrap().split(' ').map(|x| x.parse().unwrap()).collect();
    let n = a.len();
    let mut t = SegTree::new(&a);
    let mut out = String::new();
    for line in lines {
        let f: Vec<&str> = line.split(' ').collect();
        let (l, r) = (f[1].parse().unwrap(), f[2].parse().unwrap());
        match f[0] {
            "add" | "set" => t.update(1, 0, n - 1, l, r, f[0] == "set", f[3].parse().unwrap()),
            op => {
                let (s, m) = t.query(1, 0, n - 1, l, r);
                writeln!(out, "{}", if op == "sum" { s } else { m }).unwrap();
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
