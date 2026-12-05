use std::io::{self, Read, Write};

fn inf(x: f64) -> Option<String> {
    x.is_infinite().then(|| if x < 0.0 { "-inf" } else { "inf" }.to_string())
}

fn short(x: f64) -> String {
    if let Some(s) = inf(x) {
        return s;
    }
    let sign = if x.is_sign_negative() { "-" } else { "" };
    if x == 0.0 {
        return format!("{sign}0");
    }
    // {:e} gives a shortest round-tripping digit string, but not always the nearest one when two
    // are equally near; the correctly rounded string of the same length wins whenever it round-trips.
    let shortest = format!("{:e}", x.abs());
    let len = shortest.split_once('e').unwrap().0.replace('.', "").len();
    let nearest = format!("{:.*e}", len - 1, x.abs());
    let e = if nearest.parse::<f64>() == Ok(x.abs()) { nearest } else { shortest };
    let (mant, exp) = e.split_once('e').unwrap();
    let d: String = mant.chars().filter(|c| *c != '.').collect();
    let p: i32 = exp.parse().unwrap();
    let n = d.len() as i32;
    let body = if (-5..=14).contains(&p) {
        if p >= n - 1 {
            d + &"0".repeat((p - n + 1) as usize)
        } else if p >= 0 {
            format!("{}.{}", &d[..=p as usize], &d[p as usize + 1..])
        } else {
            format!("0.{}{}", "0".repeat((-p - 1) as usize), d)
        }
    } else {
        let rest = if n > 1 { format!(".{}", &d[1..]) } else { String::new() };
        format!("{}{}e{}{}", &d[..1], rest, if p >= 0 { '+' } else { '-' }, p.abs())
    };
    format!("{sign}{body}")
}

fn sci(x: f64, k: usize) -> String {
    if let Some(s) = inf(x) {
        return s;
    }
    let e = format!("{x:.k$e}");
    let (mant, exp) = e.split_once('e').unwrap();
    let p: i32 = exp.parse().unwrap();
    format!("{mant}e{}{:02}", if p >= 0 { '+' } else { '-' }, p.abs())
}

fn run(line: &str) -> String {
    let a: Vec<&str> = line.split(' ').collect();
    let x: f64 = a[1].parse().unwrap();
    match a[0] {
        "short" => short(x),
        "fix" => {
            let k: usize = a[2].parse().unwrap();
            inf(x).unwrap_or_else(|| format!("{x:.k$}"))
        }
        "sci" => sci(x, a[2].parse().unwrap()),
        "bits" => format!("{:016x}", x.to_bits()),
        "next" => short(x.next_up()),
        "add" => short(x + a[2].parse::<f64>().unwrap()),
        _ => short(x * a[2].parse::<f64>().unwrap()),
    }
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
