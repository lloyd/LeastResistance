use std::collections::HashMap;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines();
    let q: usize = lines.next().unwrap().parse().unwrap();

    // A Vec would make every lookup by name and every insertion in the middle
    // O(n); a linked list over slots, found through a map, makes each command
    // O(1). Slot 0 is the sentinel before the first track and after the last;
    // a name keeps its slot after deletion.
    let mut slot: HashMap<&str, usize> = HashMap::with_capacity(q);
    let mut names: Vec<&str> = vec![""];
    let mut nxt = vec![0usize; q + 1];
    let mut prv = vec![0usize; q + 1];
    let link_after = |nxt: &mut [usize], prv: &mut [usize], x: usize, y: usize| {
        let z = nxt[y];
        nxt[y] = x;
        prv[x] = y;
        nxt[x] = z;
        prv[z] = x;
    };
    let unlink = |nxt: &mut [usize], prv: &mut [usize], x: usize| {
        nxt[prv[x]] = nxt[x];
        prv[nxt[x]] = prv[x];
    };

    let mut out = String::new();
    for line in lines.take(q) {
        let mut parts = line.split(' ');
        let op = parts.next().unwrap();
        let name = parts.next().unwrap();
        let arg = parts.next().unwrap_or("");
        let x = *slot.entry(name).or_insert_with(|| {
            names.push(name);
            names.len() - 1
        });
        match op {
            "add" => {
                let last = prv[0];
                link_after(&mut nxt, &mut prv, x, last);
            }
            "ins" => link_after(&mut nxt, &mut prv, x, slot[arg]),
            "del" => unlink(&mut nxt, &mut prv, x),
            "mv" => {
                let y = slot[arg];
                if prv[x] != y {
                    unlink(&mut nxt, &mut prv, x);
                    link_after(&mut nxt, &mut prv, x, y);
                }
            }
            "top" => {
                unlink(&mut nxt, &mut prv, x);
                link_after(&mut nxt, &mut prv, x, 0);
            }
            _ => {
                let k: usize = arg.parse().unwrap();
                let mut s = x;
                for i in 0..k {
                    if s == 0 {
                        break;
                    }
                    if i > 0 {
                        out.push(' ');
                    }
                    out.push_str(names[s]);
                    s = nxt[s];
                }
                out.push('\n');
            }
        }
    }
    let mut items = Vec::new();
    let mut s = nxt[0];
    while s != 0 {
        items.push(names[s]);
        s = nxt[s];
    }
    out.push_str(&items.len().to_string());
    out.push('\n');
    for name in items {
        out.push_str(name);
        out.push('\n');
    }
    io::stdout().lock().write_all(out.as_bytes()).unwrap();
}
