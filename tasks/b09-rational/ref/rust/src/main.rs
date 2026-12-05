use std::fmt::Write as _;
use std::io::{self, Read, Write};

type Frac = (i64, i64);

fn gcd(a: i64, mut b: i64) -> i64 {
    let mut a = a.abs();
    while b != 0 {
        (a, b) = (b, a % b);
    }
    a
}

fn parse(s: &str) -> Frac {
    let (n, d) = s.split_once('/').unwrap();
    let (n, d): (i64, i64) = (n.parse().unwrap(), d.parse().unwrap());
    let g = gcd(n, d.abs());
    if d < 0 { (-n / g, -d / g) } else { (n / g, d / g) }
}

fn add((a, b): Frac, (c, d): Frac) -> Frac {
    let g = gcd(b, d);
    let t = a * (d / g) + c * (b / g);
    let h = gcd(t, g);
    (t / h, b / g * (d / h))
}

fn mul((a, b): Frac, (c, d): Frac) -> Frac {
    let (g1, g2) = (gcd(a, d), gcd(c, b));
    (a / g1 * (c / g2), b / g2 * (d / g1))
}

fn run(out: &mut String, f: &[&str]) {
    let (mut a, mut b) = parse(f[1]);
    match f[0] {
        "floor" => return writeln!(out, "{}", a.div_euclid(b)).unwrap(),
        "cf" => {
            for k in 0.. {
                if b == 0 {
                    break;
                }
                let sep = ["[", "; ", ", "][k.min(2)];
                write!(out, "{sep}{}", a.div_euclid(b)).unwrap();
                (a, b) = (b, a.rem_euclid(b));
            }
            return out.push_str("]\n");
        }
        _ => {}
    }
    let (c, d) = parse(f[2]);
    let (n, m) = match f[0] {
        "div" if c == 0 => return out.push_str("division by zero\n"),
        "div" => mul((a, b), (d * c.signum(), c.abs())),
        "mul" => mul((a, b), (c, d)),
        "add" => add((a, b), (c, d)),
        _ => add((a, b), (-c, d)),
    };
    if f[0] == "cmp" {
        out.push_str(["<\n", "=\n", ">\n"][n.signum() as usize + 1]);
    } else {
        writeln!(out, "{n}/{m}").unwrap();
    }
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut out = String::new();
    for line in s.lines().skip(1) {
        run(&mut out, &line.split(' ').collect::<Vec<_>>());
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
