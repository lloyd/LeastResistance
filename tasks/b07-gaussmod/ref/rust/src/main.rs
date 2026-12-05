use std::io::{self, Read, Write};

fn power(mut b: i64, mut e: i64, p: i64) -> i64 {
    let mut r = 1;
    while e > 0 {
        if e & 1 == 1 {
            r = r * b % p;
        }
        b = b * b % p;
        e >>= 1;
    }
    r
}

fn line(v: &[i64]) -> String {
    v.iter().map(|x| x.to_string()).collect::<Vec<_>>().join(" ") + "\n"
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut it = s.split_ascii_whitespace().map(|t| t.parse::<i64>().unwrap());
    let (p, n, m) = (it.next().unwrap(), it.next().unwrap() as usize, it.next().unwrap() as usize);
    let mut a: Vec<Vec<i64>> = (0..n).map(|_| (0..=m).map(|_| it.next().unwrap().rem_euclid(p)).collect()).collect();
    let mut piv = vec![];
    for c in 0..=m {
        let r = piv.len();
        let Some(k) = (r..n).find(|&i| a[i][c] != 0) else { continue };
        a.swap(k, r);
        let inv = power(a[r][c], p - 2, p);
        for v in a[r].iter_mut() {
            *v = *v * inv % p;
        }
        let pr = a[r].clone();
        for (i, row) in a.iter_mut().enumerate() {
            let f = row[c];
            if i != r && f != 0 {
                for (v, w) in row.iter_mut().zip(&pr) {
                    *v = (*v - f * w).rem_euclid(p);
                }
            }
        }
        piv.push(c);
    }
    let rank = piv.len();
    let mut out = String::new();
    if piv.last() == Some(&m) {
        out += &format!("rank {}\nnone\n", rank - 1);
    } else {
        out += &format!("rank {rank}\n{}\n", if rank == m { "unique" } else { "many" });
        let mut x = vec![0; m];
        for (i, &c) in piv.iter().enumerate() {
            x[c] = a[i][m];
        }
        out += &line(&x);
        for f in (0..m).filter(|f| !piv.contains(f)) {
            x.fill(0);
            x[f] = 1;
            for (i, &c) in piv.iter().enumerate() {
                x[c] = (p - a[i][f]) % p;
            }
            out += &line(&x);
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
