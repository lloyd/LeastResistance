use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut it = s.split_ascii_whitespace().map(|t| t.parse::<i64>().unwrap());
    let mut out = String::new();
    let (r, c, k) = (it.next().unwrap() as usize, it.next().unwrap() as usize, it.next().unwrap());
    let mut m: Vec<Vec<i64>> = (0..r).map(|_| it.by_ref().take(c).collect()).collect();
    for _ in 0..k % 4 {
        m = (0..m[0].len()).map(|j| m.iter().rev().map(|row| row[j]).collect()).collect();
    }
    let join = |xs: &[i64]| xs.iter().map(|x| x.to_string()).collect::<Vec<_>>().join(" ");
    for row in &m {
        writeln!(out, "{}", join(row)).unwrap();
    }
    let mut s = vec![];
    let (mut top, mut bot, mut lef, mut rig) = (0, m.len() as i64 - 1, 0, m[0].len() as i64 - 1);
    while top <= bot && lef <= rig {
        let at = |i: i64, j: i64| m[i as usize][j as usize];
        s.extend((lef..=rig).map(|j| at(top, j)));
        s.extend((top + 1..=bot).map(|i| at(i, rig)));
        if top < bot {
            s.extend((lef..rig).rev().map(|j| at(bot, j)));
        }
        if lef < rig {
            s.extend((top + 1..bot).rev().map(|i| at(i, lef)));
        }
        (top, bot, lef, rig) = (top + 1, bot - 1, lef + 1, rig - 1);
    }
    writeln!(out, "{}", join(&s)).unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
