use std::fmt::Write as _;
use std::io::{self, Read, Write};

const GOLDEN: u64 = 0x9E37_79B9_7F4A_7C15;

fn mix64(mut z: u64) -> u64 {
    z = z.wrapping_add(GOLDEN);
    z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    z ^ (z >> 31)
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut lines = s.lines();
    let head: Vec<&str> = lines.next().unwrap().split(' ').collect();
    let (d, w): (u64, u64) = (head[0].parse().unwrap(), head[1].parse().unwrap());
    let seed: u64 = head[2].parse().unwrap();
    let plain = head[3] == "plain";
    let seeds: Vec<u64> = (0..d).map(|j| mix64(seed.wrapping_add(j.wrapping_mul(GOLDEN)))).collect();
    let mut rows = vec![vec![0i64; w as usize]; d as usize];
    let mut out = String::new();
    for line in lines.take(head[4].parse().unwrap()) {
        let f: Vec<&str> = line.split(' ').collect();
        if f[0] == "dump" {
            for r in &rows {
                let cells: Vec<String> = r.iter().map(i64::to_string).collect();
                writeln!(out, "{}", cells.join(" ")).unwrap();
            }
            continue;
        }
        let x: u64 = f[1].parse().unwrap();
        let cols: Vec<usize> = seeds.iter().map(|s| (mix64(x ^ s) % w) as usize).collect();
        let est = rows.iter().zip(&cols).map(|(r, &c)| r[c]).min().unwrap();
        if f[0] == "est" {
            writeln!(out, "{est}").unwrap();
            continue;
        }
        let c: i64 = f[2].parse().unwrap();
        for (r, &col) in rows.iter_mut().zip(&cols) {
            r[col] = if plain { r[col] + c } else { r[col].max(est + c) };
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
