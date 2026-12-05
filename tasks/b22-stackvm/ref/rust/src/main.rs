use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn pops(op: &str) -> usize {
    match op {
        "pop" | "dup" | "neg" | "not" | "jz" | "jnz" | "store" | "print" => 1,
        "swap" | "over" | "add" | "sub" | "mul" | "div" | "mod" | "eq" | "lt" | "gt" => 2,
        _ => 0,
    }
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut lines = s.lines();
    let head: Vec<usize> = lines.next().unwrap().split(' ').map(|x| x.parse().unwrap()).collect();
    let (n, limit) = (head[0], head[1]);
    let prog: Vec<(&str, i64)> = lines
        .take(n)
        .map(|l| {
            let mut p = l.split(' ');
            (p.next().unwrap(), p.next().map_or(0, |x| x.parse().unwrap()))
        })
        .collect();
    let mut st: Vec<i64> = vec![];
    let mut frames: Vec<(usize, [i64; 8])> = vec![(0, [0; 8])];
    let mut out = String::new();
    let (mut pc, mut steps) = (0, 0);
    while pc < n {
        let (op, arg) = prog[pc];
        let err = if steps == limit {
            "step limit exceeded"
        } else if st.len() < pops(op) {
            "stack underflow"
        } else if matches!(op, "div" | "mod") && st[st.len() - 1] == 0 {
            "division by zero"
        } else if matches!(op, "push" | "dup" | "over" | "load") && st.len() == 1000 {
            "stack overflow"
        } else if op == "call" && frames.len() == 256 {
            "call stack overflow"
        } else if op == "ret" && frames.len() == 1 {
            "call stack underflow"
        } else {
            ""
        };
        if !err.is_empty() {
            writeln!(out, "error: {err} at {pc}").unwrap();
            break;
        }
        steps += 1;
        pc += 1;
        let top = st.len().wrapping_sub(1);
        let locals = &mut frames.last_mut().unwrap().1;
        match op {
            "halt" => break,
            "push" => st.push(arg),
            "pop" => {
                st.pop();
            }
            "dup" => st.push(st[top]),
            "over" => st.push(st[top - 1]),
            "swap" => st.swap(top, top - 1),
            "neg" => st[top] = st[top].wrapping_neg(),
            "not" => st[top] = i64::from(st[top] == 0),
            "jmp" => pc = arg as usize,
            "jz" | "jnz" => {
                if (st.pop() == Some(0)) == (op == "jz") {
                    pc = arg as usize;
                }
            }
            "call" => {
                frames.push((pc, [0; 8]));
                pc = arg as usize;
            }
            "ret" => pc = frames.pop().unwrap().0,
            "load" => st.push(locals[arg as usize]),
            "store" => locals[arg as usize] = st.pop().unwrap(),
            "print" => writeln!(out, "{}", st.pop().unwrap()).unwrap(),
            _ => {
                let a = st.pop().unwrap();
                let b = st[top - 1];
                st[top - 1] = match op {
                    "add" => b.wrapping_add(a),
                    "sub" => b.wrapping_sub(a),
                    "mul" => b.wrapping_mul(a),
                    "div" => b.wrapping_div(a),
                    "mod" => b.wrapping_rem(a),
                    "eq" => i64::from(b == a),
                    "lt" => i64::from(b < a),
                    _ => i64::from(b > a),
                };
            }
        }
    }
    out.push_str("stack:");
    for x in &st {
        write!(out, " {x}").unwrap();
    }
    out.push('\n');
    io::stdout().write_all(out.as_bytes()).unwrap();
}
