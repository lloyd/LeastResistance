use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn positions(w: &str, m: u64, k: u64) -> impl Iterator<Item = u64> {
    let h1 = w.bytes().fold(0xCBF2_9CE4_8422_2325u64, |h, b| (h ^ u64::from(b)).wrapping_mul(0x100_0000_01B3));
    let mut z = h1.wrapping_add(0x9E37_79B9_7F4A_7C15);
    z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    let h2 = (z ^ (z >> 31)) | 1;
    (0..k).map(move |i| h1.wrapping_add(i.wrapping_mul(h2)) % m)
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut lines = s.lines();
    let head: Vec<u64> = lines.next().unwrap().split(' ').map(|x| x.parse().unwrap()).collect();
    let (m, k) = (head[0], head[1]);
    let mut bits = vec![0u8; m.div_ceil(8) as usize];
    let mut ones = 0;
    let mut out = String::new();
    for line in lines.take(head[2] as usize) {
        let (op, w) = line.split_once(' ').unwrap_or((line, ""));
        match op {
            "count" => writeln!(out, "{ones}").unwrap(),
            "dump" => {
                for b in &bits {
                    write!(out, "{b:02x}").unwrap();
                }
                out.push('\n');
            }
            "add" => {
                let mut fresh = 0;
                for p in positions(w, m, k) {
                    let (byte, bit) = (&mut bits[(p >> 3) as usize], 1u8 << (p & 7));
                    if *byte & bit == 0 {
                        *byte |= bit;
                        fresh += 1;
                    }
                }
                ones += fresh;
                writeln!(out, "{fresh}").unwrap();
            }
            _ => {
                let hit = positions(w, m, k).all(|p| bits[(p >> 3) as usize] >> (p & 7) & 1 == 1);
                out.push_str(if hit { "maybe\n" } else { "no\n" });
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
