use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut words = input.split_ascii_whitespace();
    let mut read_seq = || -> Vec<&str> {
        let n: usize = words.next().unwrap().parse().unwrap();
        words.by_ref().take(n).collect()
    };
    let a = read_seq();
    let b = read_seq();
    let (n, m) = (a.len() as i64, b.len() as i64);
    // V is stored shifted by off, so diagonal k lives at index k + off.
    let off = (n + m).min(1000) + 1;
    let at = |k: i64| (k + off) as usize;
    let mut v = vec![0i64; at(off) + 1];
    let mut trace: Vec<Vec<i64>> = vec![];
    let mut done = false;
    while !done {
        let d = trace.len() as i64;
        trace.push(v.clone());
        for k in (-d..=d).step_by(2) {
            let mut x = if k == -d || (k != d && v[at(k - 1)] < v[at(k + 1)]) {
                v[at(k + 1)]
            } else {
                v[at(k - 1)] + 1
            };
            let mut y = x - k;
            while x < n && y < m && a[x as usize] == b[y as usize] {
                x += 1;
                y += 1;
            }
            v[at(k)] = x;
            if x >= n && y >= m {
                done = true;
                break;
            }
        }
    }
    let mut script = vec![];
    let (mut x, mut y) = (n, m);
    for d in (1..trace.len() as i64).rev() {
        let t = &trace[d as usize];
        let k = x - y;
        let down = k == -d || (k != d && t[at(k - 1)] < t[at(k + 1)]);
        let pk = if down { k + 1 } else { k - 1 };
        let px = t[at(pk)];
        let py = px - pk;
        while x > if down { px } else { px + 1 } {
            x -= 1;
            script.push(format!("= {}", a[x as usize]));
        }
        script.push(if down {
            format!("+ {}", b[py as usize])
        } else {
            format!("- {}", a[px as usize])
        });
        (x, y) = (px, py);
    }
    script.extend((0..x).rev().map(|i| format!("= {}", a[i as usize])));
    script.push((trace.len() - 1).to_string());
    script.reverse();
    io::stdout().write_all((script.join("\n") + "\n").as_bytes()).unwrap();
}
