use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut words = input.split_ascii_whitespace();
    let mut out = String::new();
    if words.next() == Some("compress") {
        let w: usize = words.next().unwrap().parse().unwrap();
        let mx: usize = words.next().unwrap().parse().unwrap();
        let s = words.next().unwrap().as_bytes();
        let n = s.len();
        let mut tokens = vec![];
        let mut i = 0;
        while i < n {
            let cap = mx.min(n - 1 - i);
            let (mut best, mut off) = (0, 0);
            for j in (i.saturating_sub(w)..i).rev() {
                if best == cap {
                    break;
                }
                let l = (0..cap).take_while(|&l| s[j + l] == s[i + l]).count();
                if l > best {
                    (best, off) = (l, i - j);
                }
            }
            tokens.push((off, best, s[i + best] as char));
            i += best + 1;
        }
        writeln!(out, "{}", tokens.len()).unwrap();
        for (off, len, c) in tokens {
            writeln!(out, "{off} {len} {c}").unwrap();
        }
    } else {
        let k: usize = words.next().unwrap().parse().unwrap();
        let mut text: Vec<u8> = vec![];
        for _ in 0..k {
            let off: usize = words.next().unwrap().parse().unwrap();
            let len: usize = words.next().unwrap().parse().unwrap();
            for _ in 0..len {
                text.push(text[text.len() - off]);
            }
            text.push(words.next().unwrap().as_bytes()[0]);
        }
        out.push_str(std::str::from_utf8(&text).unwrap());
        out.push('\n');
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
