use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.split('\n');
    let encode = lines.next() == Some("encode");
    let mut sym: Vec<u8> = vec![];
    let mut weight: Vec<u64> = vec![];
    let mut text = "";
    if encode {
        text = lines.next().unwrap();
        let mut count = [0u64; 128];
        for &c in text.as_bytes() {
            count[c as usize] += 1;
        }
        for (b, &f) in count.iter().enumerate().filter(|e| *e.1 > 0) {
            sym.push(b as u8);
            weight.push(f);
        }
    } else {
        let m: usize = lines.next().unwrap().parse().unwrap();
        for line in lines.by_ref().take(m) {
            let (b, f) = line.split_once(' ').unwrap();
            sym.push(b.parse().unwrap());
            weight.push(f.parse().unwrap());
        }
    }
    let m = sym.len();
    let mut kids: Vec<[usize; 2]> = vec![];
    let mut live: Vec<usize> = (0..m).collect();
    while live.len() > 1 {
        let mut pair = [0; 2];
        for p in &mut pair {
            let best = (0..live.len()).min_by_key(|&i| (weight[live[i]], live[i])).unwrap();
            *p = live.remove(best);
        }
        kids.push(pair);
        weight.push(weight[pair[0]] + weight[pair[1]]);
        live.push(weight.len() - 1);
    }
    let root = weight.len() - 1;
    let mut code = vec![String::new(); weight.len()];
    if m == 1 {
        code[0].push('0');
    }
    for node in (m..=root).rev() {
        for (bit, &child) in kids[node - m].iter().enumerate() {
            code[child] = format!("{}{bit}", code[node]);
        }
    }

    let mut out = String::new();
    if encode {
        let mut index = [0; 128];
        writeln!(out, "{m}").unwrap();
        for (i, &b) in sym.iter().enumerate() {
            writeln!(out, "{b} {} {}", weight[i], code[i]).unwrap();
            index[b as usize] = i;
        }
        let bits: String = text.bytes().map(|c| code[index[c as usize]].as_str()).collect();
        writeln!(out, "{}", bits.len()).unwrap();
        for chunk in bits.as_bytes().chunks(8) {
            let byte = chunk.iter().fold(0u8, |acc, &c| acc << 1 | (c - b'0')) << (8 - chunk.len());
            write!(out, "{byte:02x}").unwrap();
        }
        out.push('\n');
    } else {
        let nbits: usize = lines.next().unwrap().parse().unwrap();
        let hex = lines.next().unwrap().as_bytes();
        let mut node = root;
        for i in 0..nbits {
            let digit = (hex[i / 4] as char).to_digit(16).unwrap();
            if m > 1 {
                node = kids[node - m][(digit >> (3 - i % 4) & 1) as usize];
            }
            if node < m {
                out.push(sym[node] as char);
                node = root;
            }
        }
        out.push('\n');
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
