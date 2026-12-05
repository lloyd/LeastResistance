use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut a: Vec<i64> = vec![];
    let mut out = String::new();
    for line in s.lines().skip(1) {
        let mut parts = line.split(' ');
        match (parts.next().unwrap(), a.first()) {
            ("push", _) => {
                a.push(parts.next().unwrap().parse().unwrap());
                let mut i = a.len() - 1;
                while i > 0 && a[(i - 1) / 2] > a[i] {
                    a.swap((i - 1) / 2, i);
                    i = (i - 1) / 2;
                }
            }
            ("pop" | "peek", None) => out.push_str("empty\n"),
            ("peek", Some(x)) => writeln!(out, "{x}").unwrap(),
            ("pop", Some(&x)) => {
                writeln!(out, "{x}").unwrap();
                a.swap_remove(0);
                let mut i = 0;
                while 2 * i + 1 < a.len() {
                    let mut c = 2 * i + 1;
                    if c + 1 < a.len() && a[c + 1] < a[c] {
                        c += 1;
                    }
                    if a[c] >= a[i] {
                        break;
                    }
                    a.swap(c, i);
                    i = c;
                }
            }
            ("size", _) => writeln!(out, "{}", a.len()).unwrap(),
            _ => {
                out.push_str("heap:");
                for x in &a {
                    write!(out, " {x}").unwrap();
                }
                out.push('\n');
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
