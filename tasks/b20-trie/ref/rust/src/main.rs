use std::io::{self, Read, Write};

#[derive(Default)]
struct Node {
    kids: [Option<Box<Node>>; 26],
    count: usize,
    word: bool,
}

fn find<'a>(mut n: &'a Node, p: &str) -> Option<&'a Node> {
    for b in p.bytes() {
        n = n.kids[(b - b'a') as usize].as_deref()?;
    }
    Some(n)
}

fn size(n: &Node) -> usize {
    1 + n.kids.iter().flatten().map(|c| size(c)).sum::<usize>()
}

fn remove(mut n: &mut Node, p: &str, k: usize) -> usize {
    for b in p.bytes() {
        n.count -= k;
        let slot = &mut n.kids[(b - b'a') as usize];
        if slot.as_ref().unwrap().count == k {
            return size(&slot.take().unwrap());
        }
        n = slot.as_mut().unwrap();
    }
    n.count -= k;
    n.word = false;
    0
}

fn ser(n: &Node, out: &mut String) {
    for (i, c) in n.kids.iter().enumerate() {
        if let Some(c) = c {
            out.push((b'a' + i as u8) as char);
            if c.word {
                out.push('*');
            }
            if c.count > usize::from(c.word) {
                out.push('(');
                ser(c, out);
                out.push(')');
            }
        }
    }
}

fn list(n: &Node, s: &mut String, left: &mut usize, out: &mut Vec<String>) {
    if n.word {
        out.push(s.clone());
        *left -= 1;
    }
    for (i, c) in n.kids.iter().enumerate() {
        if *left == 0 {
            return;
        }
        if let Some(c) = c {
            s.push((b'a' + i as u8) as char);
            list(c, s, left, out);
            s.pop();
        }
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut root = Node::default();
    let mut nodes = 1;
    let mut out = String::new();
    for line in input.lines().skip(1) {
        let mut it = line.split(' ');
        let op = it.next().unwrap();
        let a = it.next().unwrap_or("");
        let b = it.next().unwrap_or("");
        let res = match op {
            "insert" if find(&root, a).is_some_and(|f| f.word) => "exists".to_string(),
            "insert" => {
                let mut n = &mut root;
                for c in a.bytes() {
                    n.count += 1;
                    let slot = &mut n.kids[(c - b'a') as usize];
                    if slot.is_none() {
                        nodes += 1;
                    }
                    n = slot.get_or_insert_with(Box::default);
                }
                n.count += 1;
                n.word = true;
                "added".to_string()
            }
            "delete" if find(&root, a).is_some_and(|f| f.word) => {
                nodes -= remove(&mut root, a, 1);
                "deleted".to_string()
            }
            "delete" => "missing".to_string(),
            "prune" | "count" => {
                let k = find(&root, a).map_or(0, |f| f.count);
                if op == "prune" && k > 0 {
                    if a.is_empty() {
                        root = Node::default();
                        nodes = 1;
                    } else {
                        nodes -= remove(&mut root, a, k);
                    }
                }
                k.to_string()
            }
            "list" => {
                let mut words = vec![];
                if let Some(f) = find(&root, b) {
                    list(f, &mut b.to_string(), &mut a.parse().unwrap(), &mut words);
                }
                if words.is_empty() { "none".to_string() } else { words.join(" ") }
            }
            "nodes" => nodes.to_string(),
            _ => {
                let mut s = "trie: ".to_string();
                ser(&root, &mut s);
                s.trim_end().to_string()
            }
        };
        out.push_str(&res);
        out.push('\n');
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
