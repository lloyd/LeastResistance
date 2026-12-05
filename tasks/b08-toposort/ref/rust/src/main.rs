use std::cmp::Reverse;
use std::collections::BinaryHeap;
use std::io::{self, Read, Write};

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut it = s.split_ascii_whitespace().map(|t| t.parse::<usize>().unwrap());
    let (n, m) = (it.next().unwrap(), it.next().unwrap());
    let mut succ = vec![Vec::new(); n + 1];
    let mut pred = vec![Vec::new(); n + 1];
    let mut deg = vec![0; n + 1];
    for _ in 0..m {
        let (u, v) = (it.next().unwrap(), it.next().unwrap());
        succ[u].push(v);
        pred[v].push(u);
        deg[v] += 1;
    }
    let mut heap: BinaryHeap<Reverse<usize>> = (1..=n).filter(|&v| deg[v] == 0).map(Reverse).collect();
    let mut order = Vec::with_capacity(n);
    while let Some(Reverse(u)) = heap.pop() {
        order.push(u);
        for &v in &succ[u] {
            deg[v] -= 1;
            if deg[v] == 0 {
                heap.push(Reverse(v));
            }
        }
    }
    let (word, list) = if order.len() == n {
        ("order", order)
    } else {
        // A vertex was removed exactly when its in-degree reached zero.
        let mut x = (1..=n).find(|&v| deg[v] > 0).unwrap();
        let mut pos = vec![usize::MAX; n + 1];
        let mut walk = Vec::new();
        while pos[x] == usize::MAX {
            pos[x] = walk.len();
            walk.push(x);
            x = pred[x].iter().copied().filter(|&p| deg[p] > 0).min().unwrap();
        }
        let mut cyc = walk.split_off(pos[x]);
        cyc.reverse();
        let k = (0..cyc.len()).min_by_key(|&i| cyc[i]).unwrap();
        cyc.rotate_left(k);
        ("cycle", cyc)
    };
    let mut out = String::from(word);
    for v in list {
        out.push(' ');
        out.push_str(&v.to_string());
    }
    out.push('\n');
    io::stdout().write_all(out.as_bytes()).unwrap();
}
