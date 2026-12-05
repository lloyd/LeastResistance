use std::cmp::Reverse;
use std::collections::BinaryHeap;
use std::io::{self, Read};

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut tok = s.split_ascii_whitespace();
    let rows: usize = tok.next().unwrap().parse().unwrap();
    let cols: usize = tok.next().unwrap().parse().unwrap();
    let grid: Vec<u8> = tok.take(rows).flat_map(|line| line.bytes()).collect();
    let start = grid.iter().position(|&b| b == b'S').unwrap();
    let goal = grid.iter().position(|&b| b == b'G').unwrap();
    let h = |x: usize| (x / cols).abs_diff(goal / cols) + (x % cols).abs_diff(goal % cols);
    let mut g = vec![usize::MAX; grid.len()];
    let mut parent = vec![0; grid.len()];
    let mut closed = vec![false; grid.len()];
    g[start] = 0;
    let mut open = BinaryHeap::from([Reverse((h(start), h(start), start))]);
    let mut expanded = 0;
    while let Some(Reverse((f, hx, x))) = open.pop() {
        if closed[x] || f - hx != g[x] {
            continue;
        }
        closed[x] = true;
        expanded += 1;
        if x == goal {
            break;
        }
        let (r, c) = (x / cols, x % cols);
        let nbs = [
            (r > 0).then(|| x - cols),
            (r + 1 < rows).then(|| x + cols),
            (c > 0).then(|| x - 1),
            (c + 1 < cols).then(|| x + 1),
        ];
        for y in nbs.into_iter().flatten() {
            if grid[y] == b'#' || closed[y] {
                continue;
            }
            let ng = g[x] + if grid[y].is_ascii_digit() { (grid[y] - b'0') as usize } else { 1 };
            if ng < g[y] {
                g[y] = ng;
                parent[y] = x;
                open.push(Reverse((ng + h(y), h(y), y)));
            }
        }
    }
    if !closed[goal] {
        println!("unreachable\nexpanded {expanded}");
        return;
    }
    let mut path = Vec::new();
    let mut y = goal;
    while y != start {
        let p = parent[y];
        path.push(if y + cols == p {
            'U'
        } else if p + cols == y {
            'D'
        } else if y + 1 == p {
            'L'
        } else {
            'R'
        });
        y = p;
    }
    let path: String = path.iter().rev().collect();
    println!("cost {}\nexpanded {expanded}\npath {path}", g[goal]);
}
