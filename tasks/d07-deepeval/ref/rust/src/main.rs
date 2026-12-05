use std::fmt::Write as _;
use std::io::{self, Read, Write};

const M: i64 = 1_000_003;

struct Frame {
    op: u8,
    acc: i64,
    count: u32,
}

fn fold(op: u8, acc: i64, v: i64) -> i64 {
    match op {
        b'+' => (acc + v) % M,
        b'*' => acc * v % M,
        b'-' => (acc - v).rem_euclid(M),
        b'a' => acc.max(v),
        _ => acc.min(v),
    }
}

// Nesting reaches hundreds of thousands of levels, more than the main
// thread's stack holds as recursion, so open expressions live on a Vec.
fn evaluate(line: &[u8], stack: &mut Vec<Frame>) -> i64 {
    stack.clear();
    let mut result = 0;
    let (mut i, e) = (0, line.len());
    while i < e {
        let c = line[i];
        if c == b' ' {
            i += 1;
            continue;
        }
        if c == b'(' {
            let mut op = line[i + 1];
            if op == b'm' {
                op = line[i + 2];
                i += 4;
            } else {
                i += 2;
            }
            stack.push(Frame { op, acc: 0, count: 0 });
            continue;
        }
        let mut v = 0i64;
        while i < e && line[i].is_ascii_digit() {
            v = v * 10 + i64::from(line[i] - b'0');
            i += 1;
        }
        loop {
            let Some(top) = stack.last_mut() else {
                result = v;
                break;
            };
            top.acc = if top.count == 0 { v } else { fold(top.op, top.acc, v) };
            top.count += 1;
            if i >= e || line[i] != b')' {
                break;
            }
            i += 1;
            let f = stack.pop().unwrap();
            v = if f.op == b'-' && f.count == 1 { (M - f.acc) % M } else { f.acc };
        }
    }
    result
}

fn main() {
    let mut data = Vec::new();
    io::stdin().read_to_end(&mut data).unwrap();
    let mut lines = data.split(|&b| b == b'\n');
    let t: usize = std::str::from_utf8(lines.next().unwrap()).unwrap().trim().parse().unwrap();
    let mut stack = Vec::new();
    let mut out = String::new();
    for line in lines.take(t) {
        writeln!(out, "{}", evaluate(line, &mut stack)).unwrap();
    }
    io::stdout().lock().write_all(out.as_bytes()).unwrap();
}
