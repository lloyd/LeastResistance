use std::io::{self, Read, Write};

// i64::MIN / -1 panics even in release builds, so every division goes through wrapping_*.
fn fdiv(a: i64, b: i64) -> i64 {
    let q = a.wrapping_div(b);
    if a.wrapping_rem(b) != 0 && (a < 0) != (b < 0) {
        q - 1
    } else {
        q
    }
}

fn binary(op: &str, a: u64, b: u64) -> Option<u64> {
    let (sa, sb, n) = (a as i64, b as i64, (b & 63) as u32);
    if b == 0 && matches!(op, "div" | "mod" | "fdiv" | "fmod" | "udiv" | "umod") {
        return None;
    }
    Some(match op {
        "add" => a.wrapping_add(b),
        "sub" => a.wrapping_sub(b),
        "mul" => a.wrapping_mul(b),
        "div" => sa.wrapping_div(sb) as u64,
        "mod" => sa.wrapping_rem(sb) as u64,
        "fdiv" => fdiv(sa, sb) as u64,
        "fmod" => sa.wrapping_sub(sb.wrapping_mul(fdiv(sa, sb))) as u64,
        "udiv" => a / b,
        "umod" => a % b,
        "and" => a & b,
        "or" => a | b,
        "xor" => a ^ b,
        "shl" => a << n,
        "shr" => a >> n,
        "sar" => (sa >> n) as u64,
        "rotl" => a.rotate_left(n),
        "lt" => u64::from(sa < sb),
        "ult" => u64::from(a < b),
        "mulhu" => ((u128::from(a) * u128::from(b)) >> 64) as u64,
        "mulhs" => ((i128::from(sa) * i128::from(sb)) >> 64) as u64,
        "addv" => u64::from(sa.checked_add(sb).is_none()),
        "subv" => u64::from(sa.checked_sub(sb).is_none()),
        "mulv" => u64::from(sa.checked_mul(sb).is_none()),
        _ => unreachable!("unknown operation {op}"),
    })
}

fn literal(tok: &str) -> u64 {
    if let Some(hex) = tok.strip_prefix("0x") {
        u64::from_str_radix(hex, 16).unwrap()
    } else if tok.starts_with('-') {
        tok.parse::<i64>().unwrap() as u64
    } else {
        tok.parse::<u64>().unwrap()
    }
}

const BINARY: [&str; 23] = [
    "add", "sub", "mul", "div", "mod", "fdiv", "fmod", "udiv", "umod", "and", "or", "xor", "shl", "shr", "sar",
    "rotl", "lt", "ult", "mulhu", "mulhs", "addv", "subv", "mulv",
];

fn run(line: &str) -> String {
    let mut st: Vec<u64> = Vec::new();
    for tok in line.split(' ') {
        let n = st.len();
        match tok {
            "neg" => st[n - 1] = st[n - 1].wrapping_neg(),
            "not" => st[n - 1] = !st[n - 1],
            "dup" => st.push(st[n - 1]),
            "drop" => {
                st.pop();
            }
            "swap" => st.swap(n - 1, n - 2),
            "over" => st.push(st[n - 2]),
            _ if BINARY.contains(&tok) => {
                let b = st.pop().unwrap();
                let a = st.pop().unwrap();
                match binary(tok, a, b) {
                    Some(r) => st.push(r),
                    None => return "error".to_string(),
                }
            }
            _ => st.push(literal(tok)),
        }
    }
    let v = st[st.len() - 1];
    format!("{} {} {:016x}", v as i64, v, v)
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut lines = s.split('\n');
    let n: usize = lines.next().unwrap().parse().unwrap();
    let mut out = String::new();
    for line in lines.take(n) {
        out += &run(line);
        out.push('\n');
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
