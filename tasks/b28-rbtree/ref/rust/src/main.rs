use std::fmt::Write as _;
use std::io::{self, Read, Write};

// Node 0 is the black nil sentinel; deletion fixup reads and writes its parent.
struct Tree {
    key: Vec<i64>,
    ch: Vec<[usize; 2]>,
    par: Vec<usize>,
    sz: Vec<usize>,
    red: Vec<bool>,
    root: usize,
}

impl Tree {
    fn rotate(&mut self, x: usize, d: usize) {
        let y = self.ch[x][1 - d];
        let m = self.ch[y][d];
        let p = self.par[x];
        self.ch[x][1 - d] = m;
        if m != 0 {
            self.par[m] = x;
        }
        self.par[y] = p;
        self.replace_child(p, x, y);
        self.ch[y][d] = x;
        self.par[x] = y;
        self.sz[y] = self.sz[x];
        self.sz[x] = self.sz[self.ch[x][0]] + self.sz[self.ch[x][1]] + 1;
    }

    fn replace_child(&mut self, p: usize, old: usize, new: usize) {
        if p == 0 {
            self.root = new;
        } else {
            let side = usize::from(self.ch[p][1] == old);
            self.ch[p][side] = new;
        }
    }

    fn find(&self, k: i64) -> usize {
        let mut x = self.root;
        while x != 0 && self.key[x] != k {
            x = self.ch[x][usize::from(k > self.key[x])];
        }
        x
    }

    fn transplant(&mut self, u: usize, v: usize) {
        let p = self.par[u];
        self.replace_child(p, u, v);
        self.par[v] = p;
    }

    fn insert(&mut self, k: i64) {
        if self.find(k) != 0 {
            return;
        }
        let mut z = self.key.len();
        let (mut p, mut x) = (0, self.root);
        while x != 0 {
            self.sz[x] += 1;
            p = x;
            x = self.ch[x][usize::from(k > self.key[x])];
        }
        self.key.push(k);
        self.ch.push([0, 0]);
        self.par.push(p);
        self.sz.push(1);
        self.red.push(true);
        if p == 0 {
            self.root = z;
        } else {
            self.ch[p][usize::from(k > self.key[p])] = z;
        }
        while self.red[self.par[z]] {
            let q = self.par[z];
            let g = self.par[q];
            let d = usize::from(self.ch[g][1] == q);
            let y = self.ch[g][1 - d];
            if self.red[y] {
                self.red[q] = false;
                self.red[y] = false;
                self.red[g] = true;
                z = g;
            } else {
                if z == self.ch[q][1 - d] {
                    z = q;
                    self.rotate(z, d);
                }
                let p = self.par[z];
                self.red[p] = false;
                self.red[self.par[p]] = true;
                self.rotate(self.par[p], 1 - d);
            }
        }
        self.red[self.root] = false;
    }

    fn remove(&mut self, k: i64) {
        let z = self.find(k);
        if z == 0 {
            return;
        }
        let [zl, zr] = self.ch[z];
        let mut y = z;
        if zl != 0 && zr != 0 {
            y = zr;
            while self.ch[y][0] != 0 {
                y = self.ch[y][0];
            }
        }
        let mut a = self.par[y];
        while a != 0 {
            self.sz[a] -= 1;
            a = self.par[a];
        }
        let black = !self.red[y];
        let mut x;
        if zl == 0 || zr == 0 {
            x = zl.max(zr);
            self.transplant(z, x);
        } else {
            x = self.ch[y][1];
            if self.par[y] == z {
                self.par[x] = y;
            } else {
                self.transplant(y, x);
                self.ch[y][1] = zr;
                self.par[zr] = y;
            }
            self.transplant(z, y);
            self.ch[y][0] = zl;
            self.par[zl] = y;
            self.red[y] = self.red[z];
            self.sz[y] = self.sz[z];
        }
        if !black {
            return;
        }
        while x != self.root && !self.red[x] {
            let p = self.par[x];
            let d = usize::from(self.ch[p][0] != x);
            let mut w = self.ch[p][1 - d];
            if self.red[w] {
                self.red[w] = false;
                self.red[p] = true;
                self.rotate(p, d);
                w = self.ch[p][1 - d];
            }
            if !self.red[self.ch[w][0]] && !self.red[self.ch[w][1]] {
                self.red[w] = true;
                x = p;
            } else {
                if !self.red[self.ch[w][1 - d]] {
                    self.red[self.ch[w][d]] = false;
                    self.red[w] = true;
                    self.rotate(w, 1 - d);
                    w = self.ch[p][1 - d];
                }
                self.red[w] = self.red[p];
                self.red[p] = false;
                self.red[self.ch[w][1 - d]] = false;
                self.rotate(p, d);
                x = self.root;
            }
        }
        self.red[x] = false;
    }
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut t = Tree { key: vec![0], ch: vec![[0, 0]], par: vec![0], sz: vec![0], red: vec![false], root: 0 };
    let mut out = String::new();
    for line in s.lines().skip(1) {
        let mut parts = line.split(' ');
        let op = parts.next().unwrap();
        let v: i64 = parts.next().map_or(0, |a| a.parse().unwrap());
        match op {
            "insert" => t.insert(v),
            "delete" => t.remove(v),
            "rank" => {
                let (mut r, mut x) = (0, t.root);
                while x != 0 {
                    if t.key[x] < v {
                        r += t.sz[t.ch[x][0]] + 1;
                        x = t.ch[x][1];
                    } else {
                        x = t.ch[x][0];
                    }
                }
                writeln!(out, "{r}").unwrap();
            }
            "select" => {
                let mut i = v as usize;
                if i > t.sz[t.root] {
                    out.push_str("none\n");
                    continue;
                }
                let mut x = t.root;
                while i != t.sz[t.ch[x][0]] + 1 {
                    if i <= t.sz[t.ch[x][0]] {
                        x = t.ch[x][0];
                    } else {
                        i -= t.sz[t.ch[x][0]] + 1;
                        x = t.ch[x][1];
                    }
                }
                writeln!(out, "{}", t.key[x]).unwrap();
            }
            _ => {
                out.push_str("tree:");
                let mut st = if t.root != 0 { vec![t.root] } else { vec![] };
                while let Some(x) = st.pop() {
                    write!(out, " {}{}", t.key[x], if t.red[x] { 'R' } else { 'B' }).unwrap();
                    st.extend(t.ch[x].iter().rev().filter(|&&c| c != 0));
                }
                out.push('\n');
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
