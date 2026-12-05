use std::fmt::Write as _;
use std::io::{self, Read, Write};

#[derive(Clone, Copy, PartialEq)]
enum Slot {
    Empty,
    Tomb,
    Live(i64, i64),
}

fn mix64(mut z: u64) -> u64 {
    z = z.wrapping_add(0x9E37_79B9_7F4A_7C15);
    z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    z ^ (z >> 31)
}

fn home(k: i64, m: usize) -> usize {
    (mix64(k as u64) & (m as u64 - 1)) as usize
}

fn place(t: &mut [Slot], k: i64, v: i64) {
    let m = t.len();
    let mut i = home(k, m);
    let mut j = 1;
    while t[i] != Slot::Empty {
        i = (i + j) & (m - 1);
        j += 1;
    }
    t[i] = Slot::Live(k, v);
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut t = vec![Slot::Empty; 8];
    let (mut live, mut tomb) = (0usize, 0usize);
    let mut out = String::new();
    for line in s.lines().skip(1) {
        let f: Vec<&str> = line.split(' ').collect();
        if f[0] == "dump" {
            write!(out, "size {} live {live} tomb {tomb}:", t.len()).unwrap();
            for s in &t {
                match s {
                    Slot::Empty => out.push_str(" ."),
                    Slot::Tomb => out.push_str(" #"),
                    Slot::Live(k, v) => write!(out, " {k}={v}").unwrap(),
                }
            }
            out.push('\n');
            continue;
        }
        let k: i64 = f[1].parse().unwrap();
        let m = t.len();
        let (mut i, mut j, mut first) = (home(k, m), 1, None);
        loop {
            match t[i] {
                Slot::Empty => break,
                Slot::Live(key, _) if key == k => break,
                Slot::Tomb if first.is_none() => first = Some(i),
                _ => {}
            }
            i = (i + j) & (m - 1);
            j += 1;
        }
        match (f[0], t[i]) {
            ("get", Slot::Live(_, v)) => writeln!(out, "{v}").unwrap(),
            ("get" | "del", Slot::Empty) => out.push_str("missing\n"),
            ("del", _) => {
                t[i] = Slot::Tomb;
                live -= 1;
                tomb += 1;
                out.push_str("deleted\n");
            }
            (_, Slot::Live(..)) => {
                t[i] = Slot::Live(k, f[2].parse().unwrap());
                out.push_str("updated\n");
            }
            _ => {
                let v = f[2].parse().unwrap();
                if 4 * (live + tomb + 1) > 3 * m {
                    let size = (2 * (live + 1)).next_power_of_two().max(8);
                    let mut n = vec![Slot::Empty; size];
                    for s in &t {
                        if let Slot::Live(key, val) = *s {
                            place(&mut n, key, val);
                        }
                    }
                    place(&mut n, k, v);
                    t = n;
                    tomb = 0;
                } else {
                    t[first.unwrap_or(i)] = Slot::Live(k, v);
                    if first.is_some() {
                        tomb -= 1;
                    }
                }
                live += 1;
                out.push_str("inserted\n");
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
