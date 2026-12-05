use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut out = String::new();
    for line in s.lines().skip(1) {
        let (op, t) = line.split_once(' ').unwrap();
        let b = t.as_bytes();
        let mut i = 0;
        while i < b.len() {
            let mut j = i;
            if op == "E" {
                while j < b.len() && b[j] == b[i] {
                    j += 1;
                }
                write!(out, "{}{}", j - i, b[i] as char).unwrap();
            } else {
                while b[j].is_ascii_digit() {
                    j += 1;
                }
                out.push_str(&t[j..=j].repeat(t[i..j].parse().unwrap()));
                j += 1;
            }
            i = j;
        }
        out.push('\n');
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
