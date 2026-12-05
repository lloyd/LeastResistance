use std::io::{self, Read, Write};

const JUMP: [u64; 4] = [0x180E_C6D3_3CFD_0ABA, 0xD5A6_1266_F0C9_392C, 0xA958_2618_E03F_C9AA, 0x39AB_DC45_29B1_661C];

struct Xoshiro {
    s: [u64; 4],
}

// Release builds wrap silently, but wrapping_* says the wrap is intended and keeps debug builds alive.
impl Xoshiro {
    fn seed(&mut self, mut x: u64) {
        for w in self.s.iter_mut() {
            x = x.wrapping_add(0x9E37_79B9_7F4A_7C15);
            let mut z = (x ^ (x >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
            z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
            *w = z ^ (z >> 31);
        }
    }

    fn next(&mut self) -> u64 {
        let s = &mut self.s;
        let result = s[1].wrapping_mul(5).rotate_left(7).wrapping_mul(9);
        let t = s[1] << 17;
        s[2] ^= s[0];
        s[3] ^= s[1];
        s[1] ^= s[2];
        s[0] ^= s[3];
        s[2] ^= t;
        s[3] = s[3].rotate_left(45);
        result
    }

    fn jump(&mut self) {
        let mut acc = [0u64; 4];
        for word in JUMP {
            for b in 0..64 {
                if word >> b & 1 == 1 {
                    for (a, s) in acc.iter_mut().zip(self.s) {
                        *a ^= s;
                    }
                }
                self.next();
            }
        }
        self.s = acc;
    }

    fn range(&mut self, lo: i64, hi: i64) -> i64 {
        let span = (hi as u64).wrapping_sub(lo as u64).wrapping_add(1);
        if span == 0 {
            return self.next() as i64;
        }
        let mut m = u128::from(self.next()) * u128::from(span);
        if (m as u64) < span {
            let t = span.wrapping_neg() % span;
            while (m as u64) < t {
                m = u128::from(self.next()) * u128::from(span);
            }
        }
        (lo as u64).wrapping_add((m >> 64) as u64) as i64
    }
}

fn fnv(data: &[u8]) -> u64 {
    data.iter().fold(0xCBF2_9CE4_8422_2325, |h, &c| (h ^ u64::from(c)).wrapping_mul(0x100_0000_01B3))
}

fn text(b: &[u8]) -> &str {
    std::str::from_utf8(b).unwrap()
}

fn main() {
    // Bytes, not a String: the hashed text is the raw UTF-8 between "hash " and the line feed.
    let mut data = Vec::new();
    io::stdin().read_to_end(&mut data).unwrap();
    let lines: Vec<&[u8]> = data.split(|&c| c == b'\n').collect();
    let mut g = Xoshiro { s: [0; 4] };
    g.seed(text(lines[0]).parse().unwrap());
    let n: usize = text(lines[1]).parse().unwrap();
    let mut out = String::new();
    for line in &lines[2..2 + n] {
        let sp = line.iter().position(|&c| c == b' ').unwrap_or(line.len());
        let (op, arg) = (text(&line[..sp]), &line[(sp + 1).min(line.len())..]);
        match op {
            "next" => {
                let k: usize = text(arg).parse().unwrap();
                let r: Vec<String> = (0..k).map(|_| (g.next() as i64).to_string()).collect();
                out += &r.join(" ");
                out.push('\n');
            }
            "hash" => out += &format!("{}\n", fnv(arg)),
            "reseed" => {
                let h = fnv(arg);
                g.seed(h);
            }
            "jump" => g.jump(),
            "range" => {
                let (lo, hi) = text(arg).split_once(' ').unwrap();
                out += &format!("{}\n", g.range(lo.parse().unwrap(), hi.parse().unwrap()));
            }
            _ => {
                let k: usize = text(arg).parse().unwrap();
                let mut a: Vec<usize> = (0..k).collect();
                for i in (1..k).rev() {
                    let j = g.range(0, i as i64) as usize;
                    a.swap(i, j);
                }
                let r: Vec<String> = a.iter().map(usize::to_string).collect();
                out += &r.join(" ");
                out.push('\n');
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
