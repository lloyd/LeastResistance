use std::cmp::Reverse;
use std::collections::BinaryHeap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut it = input.split_ascii_whitespace();
    let q: usize = it.next().unwrap().parse().unwrap();

    // A sorted Vec would shift up to half a million entries on every add; two
    // heaps make each command O(log n). low holds the smaller ceil(m/2)
    // values, so its top is the median.
    let mut low: BinaryHeap<i32> = BinaryHeap::with_capacity(q);
    let mut high: BinaryHeap<Reverse<i32>> = BinaryHeap::with_capacity(q);
    let mut out = String::new();
    for t in it.take(q) {
        match t {
            "?" => {
                writeln!(out, "{}", low.peek().unwrap()).unwrap();
                continue;
            }
            "-" => {
                low.pop();
            }
            _ => {
                let x: i32 = t.parse().unwrap();
                if low.peek().is_some_and(|&m| x > m) {
                    high.push(Reverse(x));
                } else {
                    low.push(x);
                }
            }
        }
        if low.len() > high.len() + 1 {
            high.push(Reverse(low.pop().unwrap()));
        } else if low.len() < high.len() {
            low.push(high.pop().unwrap().0);
        }
    }
    io::stdout().lock().write_all(out.as_bytes()).unwrap();
}
