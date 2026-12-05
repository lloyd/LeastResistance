use std::io::{self, Read, Write};

fn main() {
    let mut data = Vec::new();
    io::stdin().read_to_end(&mut data).unwrap();
    let mut lines = data.split(|&b| b == b'\n');
    let q: usize = std::str::from_utf8(lines.next().unwrap()).unwrap().parse().unwrap();

    // Splicing one string copies the whole text on every edit; two stacks that
    // meet at the cursor make every edit cost only the characters it touches.
    // The text after the cursor is kept reversed, its first character last.
    let mut left: Vec<u8> = Vec::new();
    let mut right: Vec<u8> = Vec::new();
    let mut out: Vec<u8> = Vec::new();
    for line in lines.take(q) {
        let arg = &line[2..];
        if line[0] == b'i' {
            left.extend_from_slice(arg);
            continue;
        }
        let k: usize = std::str::from_utf8(arg).unwrap().parse().unwrap();
        match line[0] {
            b'l' => {
                let from = left.len() - k.min(left.len());
                right.extend(left.drain(from..).rev());
            }
            b'r' => {
                let from = right.len() - k.min(right.len());
                left.extend(right.drain(from..).rev());
            }
            b'b' => left.truncate(left.len() - k.min(left.len())),
            b'd' => right.truncate(right.len() - k.min(right.len())),
            _ => {
                let from = right.len() - k.min(right.len());
                out.extend(right[from..].iter().rev());
                out.push(b'\n');
            }
        }
    }
    out.extend_from_slice(&left);
    out.extend(right.iter().rev());
    out.push(b'\n');
    io::stdout().lock().write_all(&out).unwrap();
}
