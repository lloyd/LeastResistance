use std::fmt::Write as _;
use std::io::{self, Read, Write};

type Link = Option<Box<Node>>;

struct Node {
    key: (i64, i64),
    max: i64,
    h: i32,
    l: Link,
    r: Link,
}

fn h(n: &Link) -> i32 {
    n.as_ref().map_or(0, |n| n.h)
}

fn fix(n: &mut Node) {
    n.h = 1 + h(&n.l).max(h(&n.r));
    n.max = [&n.l, &n.r].iter().filter_map(|c| c.as_ref()).map(|c| c.max).fold(n.key.1, i64::max);
}

fn rot_right(mut n: Box<Node>) -> Box<Node> {
    let mut x = n.l.take().unwrap();
    n.l = x.r.take();
    fix(&mut n);
    x.r = Some(n);
    fix(&mut x);
    x
}

fn rot_left(mut n: Box<Node>) -> Box<Node> {
    let mut x = n.r.take().unwrap();
    n.r = x.l.take();
    fix(&mut n);
    x.l = Some(n);
    fix(&mut x);
    x
}

fn balance(mut n: Box<Node>) -> Box<Node> {
    fix(&mut n);
    let b = h(&n.l) - h(&n.r);
    if b > 1 {
        let l = n.l.take().unwrap();
        n.l = Some(if h(&l.l) < h(&l.r) { rot_left(l) } else { l });
        return rot_right(n);
    }
    if b < -1 {
        let r = n.r.take().unwrap();
        n.r = Some(if h(&r.r) < h(&r.l) { rot_right(r) } else { r });
        return rot_left(n);
    }
    n
}

fn insert(n: Link, k: (i64, i64)) -> Box<Node> {
    let Some(mut n) = n else {
        return Box::new(Node { key: k, max: k.1, h: 1, l: None, r: None });
    };
    if k < n.key {
        n.l = Some(insert(n.l.take(), k));
    } else {
        n.r = Some(insert(n.r.take(), k));
    }
    balance(n)
}

fn remove(n: Link, k: (i64, i64)) -> Link {
    let mut n = n.unwrap();
    if k < n.key {
        n.l = remove(n.l.take(), k);
    } else if k > n.key {
        n.r = remove(n.r.take(), k);
    } else if n.l.is_none() {
        return n.r;
    } else if n.r.is_none() {
        return n.l;
    } else {
        let mut s = n.r.as_ref().unwrap();
        while let Some(l) = &s.l {
            s = l;
        }
        n.key = s.key;
        n.r = remove(n.r.take(), n.key);
    }
    Some(balance(n))
}

fn contains(mut n: &Link, k: (i64, i64)) -> bool {
    while let Some(x) = n {
        if x.key == k {
            return true;
        }
        n = if k < x.key { &x.l } else { &x.r };
    }
    false
}

fn query(n: &Link, a: i64, b: i64, out: &mut Vec<String>) {
    let Some(n) = n else { return };
    if n.max < a {
        return;
    }
    query(&n.l, a, b, out);
    if n.key.0 > b {
        return;
    }
    if n.key.1 >= a {
        out.push(format!("{},{}", n.key.0, n.key.1));
    }
    query(&n.r, a, b, out);
}

fn pre(n: &Link, out: &mut String) {
    if let Some(n) = n {
        write!(out, " {},{},{}", n.key.0, n.key.1, n.max).unwrap();
        pre(&n.l, out);
        pre(&n.r, out);
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut root: Link = None;
    let mut size = 0;
    let mut out = String::new();
    for line in input.lines().skip(1) {
        let mut it = line.split(' ');
        let op = it.next().unwrap();
        let nums: Vec<i64> = it.map(|s| s.parse().unwrap()).collect();
        match op {
            "insert" | "delete" => {
                let k = (nums[0], nums[1]);
                let has = contains(&root, k);
                let msg = match (op, has) {
                    ("insert", false) => {
                        root = Some(insert(root.take(), k));
                        size += 1;
                        "added"
                    }
                    ("insert", true) => "exists",
                    (_, true) => {
                        root = remove(root.take(), k);
                        size -= 1;
                        "deleted"
                    }
                    _ => "missing",
                };
                out.push_str(msg);
            }
            "stab" | "overlap" => {
                let mut res = vec![];
                query(&root, nums[0], *nums.last().unwrap(), &mut res);
                out.push_str(if res.is_empty() { "none" } else { "" });
                out.push_str(&res.join(" "));
            }
            "size" => write!(out, "{size}").unwrap(),
            _ => {
                out.push_str("tree:");
                pre(&root, &mut out);
            }
        }
        out.push('\n');
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
