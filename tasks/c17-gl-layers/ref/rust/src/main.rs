mod gridline;

use gridline::{Client, Error, Point, Rect};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn rect(n: &[i64]) -> Rect {
    Rect { x: n[0].min(n[2]), y: n[1].min(n[3]), w: (n[2] - n[0]).abs() + 1, h: (n[3] - n[1]).abs() + 1 }
}

fn word(e: &Error) -> &'static str {
    match e {
        Error::NotFound(_) => "missing",
        Error::Conflict(_) => "exists",
        Error::Full(_) => "full",
        Error::OutOfBounds(_) => "outside",
        Error::Locked(_) => "locked",
        Error::Invalid(_) => "invalid",
        _ => panic!("{e}"),
    }
}

/// A new layer `target`: the first source with the others stamped on it in
/// order, or no new layer at all when a step fails.
fn flatten(client: &mut Client, m: &str, extent: Rect, target: &str, sources: &[&str]) -> Result<i64, Error> {
    client.@@gl_clone_layer(«m, sources[0], target»)?;
    let mut total = 0;
    for &src in &sources[1..] {
        match client.@@gl_stamp(«m, src, extent, target, Point { x: 0, y: 0 }, 0») {
            Ok(n) => total += n,
            Err(e) => {
                client.@@gl_drop_layer(«m, target»)?;
                return Err(e);
            }
        }
    }
    Ok(total)
}

fn command(client: &mut Client, m: &str, extent: Rect, f: &[&str]) -> Result<String, Error> {
    let num = |i: usize| -> i64 { f[i].parse().unwrap() };
    let ok = || "ok".to_string();
    match f[0] {
        "new" => client.@@gl_add_layer(«m, f[1], num(2)»).map(|_| ok()),
        "dup" => client.@@gl_clone_layer(«m, f[1], f[2]»).map(|_| ok()),
        "rename" => client.@@gl_rename_layer(«m, f[1], f[2]»).map(|_| ok()),
        "drop" => client.@@gl_drop_layer(«m, f[1]»).map(|_| ok()),
        "layers" => client.@@gl_layers(«m»).map(|names| ["layers".to_string()].into_iter().chain(names).collect::<Vec<_>>().join(" ")),
        "stamp" | "copy" => {
            let r = rect(&[num(2), num(3), num(4), num(5)]);
            let at = Point { x: num(7), y: num(8) };
            let n = if f[0] == "stamp" {
                client.@@gl_stamp(«m, f[1], r, f[6], at, 0»)?
            } else {
                client.@@gl_copy_rect(«m, f[1], r, f[6], at»)?
            };
            Ok(format!("changed {n}"))
        }
        "lock" => client.@@gl_lock(«m, rect(&[num(1), num(2), num(3), num(4)])»).map(|id| format!("lock {id}")),
        "unlock" => client.@@gl_unlock(«m, num(1)»).map(|_| ok()),
        "locks" => {
            let held = client.@@gl_locks(«m»)?;
            let mut text = String::new();
            for (id, r) in &held {
                writeln!(text, "{id} {} {} {} {}", r.x, r.y, r.x + r.w - 1, r.y + r.h - 1).unwrap();
            }
            write!(text, "locks {}", held.len()).unwrap();
            Ok(text)
        }
        "flatten" => flatten(client, m, extent, f[1], &f[2..]).map(|n| format!("changed {n}")),
        _ => Ok(String::new()),
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines().filter(|l| !l.trim().is_empty());
    let m = lines.next().unwrap().split_whitespace().nth(1).unwrap().to_string();
    let mut client = gridline::connect();
    let extent = match client.@@gl_extent(«&m») {
        Ok(r) => r,
        Err(Error::NotFound(_)) => {
            println!("no map");
            return;
        }
        Err(e) => panic!("{e}"),
    };
    let mut out = String::new();
    for line in lines {
        let f: Vec<&str> = line.split_whitespace().collect();
        match command(&mut client, &m, extent, &f) {
            Ok(text) => writeln!(out, "{text}").unwrap(),
            Err(e) => writeln!(out, "{}", word(&e)).unwrap(),
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
