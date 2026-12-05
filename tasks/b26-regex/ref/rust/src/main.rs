use std::io::{self, Read};

const ALL: u32 = (1 << 26) - 1;

struct Nfa<'a> {
    pat: &'a [u8],
    pos: usize,
    mask: Vec<u32>,
    out: Vec<usize>,
    eps: Vec<Vec<usize>>,
}

impl Nfa<'_> {
    fn node(&mut self, mask: u32, out: usize) -> usize {
        self.mask.push(mask);
        self.out.push(out);
        self.eps.push(vec![]);
        self.mask.len() - 1
    }

    fn peek(&self) -> u8 {
        self.pat.get(self.pos).copied().unwrap_or(0)
    }

    fn alt(&mut self) -> (usize, usize) {
        let (mut s, mut e) = self.seq();
        while self.peek() == b'|' {
            self.pos += 1;
            let (gs, ge) = self.seq();
            let (s2, e2) = (self.node(0, 0), self.node(0, 0));
            self.eps[s2].extend([s, gs]);
            self.eps[e].push(e2);
            self.eps[ge].push(e2);
            (s, e) = (s2, e2);
        }
        (s, e)
    }

    fn seq(&mut self) -> (usize, usize) {
        let s = self.node(0, 0);
        let mut e = s;
        while !matches!(self.peek(), 0 | b'|' | b')') {
            let (gs, ge) = self.piece();
            self.eps[e].push(gs);
            e = ge;
        }
        (s, e)
    }

    fn piece(&mut self) -> (usize, usize) {
        let (s, e) = self.atom();
        let q = self.peek();
        if matches!(q, b'*' | b'+' | b'?') {
            self.pos += 1;
        }
        match q {
            b'*' => {
                let (s2, e2) = (self.node(0, 0), self.node(0, 0));
                self.eps[s2].extend([s, e2]);
                self.eps[e].extend([s, e2]);
                (s2, e2)
            }
            b'+' => {
                let e2 = self.node(0, 0);
                self.eps[e].extend([s, e2]);
                (s, e2)
            }
            b'?' => {
                let s2 = self.node(0, 0);
                self.eps[s2].extend([s, e]);
                (s2, e)
            }
            _ => (s, e),
        }
    }

    fn atom(&mut self) -> (usize, usize) {
        let c = self.pat[self.pos];
        self.pos += 1;
        let m = match c {
            b'(' => {
                let f = self.alt();
                self.pos += 1;
                return f;
            }
            b'.' => ALL,
            b'[' => {
                let neg = self.peek() == b'^';
                self.pos += usize::from(neg);
                let mut m = 0;
                while self.pat[self.pos] != b']' {
                    let (lo, mut hi) = (self.pat[self.pos], self.pat[self.pos]);
                    if self.pat[self.pos + 1] == b'-' {
                        hi = self.pat[self.pos + 2];
                        self.pos += 2;
                    }
                    self.pos += 1;
                    for k in lo..=hi {
                        m |= 1 << (k - b'a');
                    }
                }
                self.pos += 1;
                if neg { ALL & !m } else { m }
            }
            _ => 1 << (c - b'a'),
        };
        let e = self.node(0, 0);
        (self.node(m, e), e)
    }

    fn closure(&self, states: Vec<usize>, seen: &mut [usize], stamp: usize) -> Vec<usize> {
        let mut stack = vec![];
        for t in states {
            if seen[t] != stamp {
                seen[t] = stamp;
                stack.push(t);
            }
        }
        let mut list = vec![];
        while let Some(u) = stack.pop() {
            list.push(u);
            for &t in &self.eps[u] {
                if seen[t] != stamp {
                    seen[t] = stamp;
                    stack.push(t);
                }
            }
        }
        list
    }
}

fn search(pat: &str, s: &[u8]) -> String {
    let mut nfa = Nfa { pat: pat.as_bytes(), pos: 0, mask: vec![], out: vec![], eps: vec![] };
    let (start, accept) = nfa.alt();
    let mut seen = vec![0; nfa.mask.len()];
    let mut stamp = 0;
    for i in 0..=s.len() {
        stamp += 1;
        let mut cur = nfa.closure(vec![start], &mut seen, stamp);
        let mut best = (seen[accept] == stamp).then_some(i);
        for (j, &c) in s.iter().enumerate().skip(i) {
            if cur.is_empty() {
                break;
            }
            let bit = 1 << (c - b'a');
            let next = cur.iter().filter(|&&t| nfa.mask[t] & bit != 0).map(|&t| nfa.out[t]).collect();
            stamp += 1;
            cur = nfa.closure(next, &mut seen, stamp);
            if seen[accept] == stamp {
                best = Some(j + 1);
            }
        }
        if let Some(b) = best {
            return format!("{i} {b}");
        }
    }
    "none".to_string()
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let lines: Vec<&str> = input.split('\n').collect();
    let q: usize = lines[0].parse().unwrap();
    let res: Vec<String> = (0..q).map(|k| search(lines[2 * k + 1], lines[2 * k + 2].as_bytes())).collect();
    println!("{}", res.join("\n"));
}
