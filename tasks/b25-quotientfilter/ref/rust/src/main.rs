use std::fmt::Write as _;
use std::io::{self, Read, Write};

#[derive(Clone)]
struct Filter {
    count: usize,
    occ: Vec<bool>,
    cont: Vec<bool>,
    shf: Vec<bool>,
    rem: Vec<u64>,
}

impl Filter {
    fn new(n: usize) -> Self {
        Filter { count: 0, occ: vec![false; n], cont: vec![false; n], shf: vec![false; n], rem: vec![0; n] }
    }

    fn next(&self, i: usize) -> usize {
        (i + 1) & (self.rem.len() - 1)
    }

    fn used(&self, i: usize) -> bool {
        self.occ[i] || self.cont[i] || self.shf[i]
    }

    fn run_start(&self, x: usize) -> usize {
        let mut b = x;
        while self.shf[b] {
            b = b.wrapping_sub(1) & (self.rem.len() - 1);
        }
        let mut s = b;
        while b != x {
            s = self.next(s);
            while self.cont[s] {
                s = self.next(s);
            }
            b = self.next(b);
            while !self.occ[b] {
                b = self.next(b);
            }
        }
        s
    }

    fn run(&self, x: usize) -> Vec<u64> {
        let mut p = self.run_start(x);
        let mut out = vec![self.rem[p]];
        p = self.next(p);
        while self.cont[p] {
            out.push(self.rem[p]);
            p = self.next(p);
        }
        out
    }

    fn insert(&mut self, x: usize, v: u64) -> bool {
        if !self.used(x) {
            self.occ[x] = true;
            self.rem[x] = v;
            self.count += 1;
            return true;
        }
        let had = self.occ[x];
        self.occ[x] = true;
        let s = self.run_start(x);
        let mut p = s;
        if had {
            while self.rem[p] < v && self.cont[self.next(p)] {
                p = self.next(p);
            }
            if self.rem[p] == v {
                return false;
            }
            if self.rem[p] < v {
                p = self.next(p);
            }
        }
        let (mut rem, mut cont, mut shf, mut i) = (v, had && p != s, p != x, p);
        loop {
            let empty = !self.used(i);
            std::mem::swap(&mut rem, &mut self.rem[i]);
            std::mem::swap(&mut cont, &mut self.cont[i]);
            self.shf[i] = shf;
            shf = true;
            if empty {
                break;
            }
            i = self.next(i);
        }
        if had && p == s {
            let t = self.next(s);
            self.cont[t] = true;
        }
        self.count += 1;
        true
    }
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut lines = s.lines();
    let head: Vec<u32> = lines.next().unwrap().split(' ').map(|x| x.parse().unwrap()).collect();
    let (qbits, rbits) = (head[0], head[1]);
    let mut filters = vec![Filter::new(1 << qbits); 2];
    let mut out = String::new();
    for line in lines.take(head[2] as usize) {
        let w: Vec<&str> = line.split(' ').collect();
        let id = usize::from(w[1] == "B");
        match w[0] {
            "count" => writeln!(out, "{}", filters[id].count).unwrap(),
            "dump" => {
                let f = &filters[id];
                out.push_str(w[1]);
                out.push(':');
                for i in 0..f.rem.len() {
                    if f.used(i) {
                        let (o, c, s) = (u8::from(f.occ[i]), u8::from(f.cont[i]), u8::from(f.shf[i]));
                        write!(out, " {o}{c}{s}:{}", f.rem[i]).unwrap();
                    } else {
                        out.push_str(" .");
                    }
                }
                out.push('\n');
            }
            "merge" => {
                let src = filters[1 - id].clone();
                let mut added = 0;
                for x in (0..src.occ.len()).filter(|&x| src.occ[x]) {
                    for v in src.run(x) {
                        added += usize::from(filters[id].insert(x, v));
                    }
                }
                writeln!(out, "{added}").unwrap();
            }
            op => {
                let mut z: u64 = w[2].parse().unwrap();
                z = z.wrapping_add(0x9E37_79B9_7F4A_7C15);
                z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
                z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
                let fp = (z ^ (z >> 31)) >> (64 - qbits - rbits);
                let (x, v) = ((fp >> rbits) as usize, fp & ((1 << rbits) - 1));
                let f = &mut filters[id];
                let found = if op == "insert" { !f.insert(x, v) } else { f.occ[x] && f.run(x).contains(&v) };
                out.push_str(match (op, found) {
                    ("insert", false) => "ok\n",
                    ("insert", true) => "dup\n",
                    (_, true) => "yes\n",
                    _ => "no\n",
                });
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
