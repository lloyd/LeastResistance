mod gridline;

use gridline::{Error, Point, Rect};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn points(n: &[i64]) -> Vec<Point> {
    n.chunks(2).map(|c| Point { x: c[0], y: c[1] }).collect()
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines().filter(|l| !l.trim().is_empty());
    let head: Vec<String> = lines.next().unwrap().split_whitespace().map(String::from).collect();
    let (m, layer) = (head[1].as_str(), head[2].as_str());
    let (w, h): (i64, i64) = (head[3].parse().unwrap(), head[4].parse().unwrap());
    let mut client = gridline::connect();
    let mut out = String::new();

    let has = match client.@@gl_has_layer(«m, layer») {
        Ok(has) => has,
        Err(Error::NotFound(_)) => {
            client.@@gl_create_map(«m, w, h»).unwrap();
            out.push_str("new map\n");
            false
        }
        Err(e) => panic!("{e}"),
    };
    if !has {
        client.@@gl_add_layer(«m, layer, 0»).unwrap();
        out.push_str("new layer\n");
    }

    let mut extent: Option<Rect> = None;
    for line in lines {
        let f: Vec<&str> = line.split_whitespace().collect();
        let n: Vec<i64> = f[1..].iter().map(|s| s.parse().unwrap()).collect();
        let changed = |v: i64| format!("changed {v}");
        let result: Result<String, Error> = match f[0] {
            "dot" => client.@@gl_set(«m, layer, Point { x: n[0], y: n[1] }, n[2]»).map(|v| format!("was {v}")),
            "rect" => {
                let r = Rect { x: n[0].min(n[2]), y: n[1].min(n[3]), w: (n[2] - n[0]).abs() + 1, h: (n[3] - n[1]).abs() + 1 };
                client.@@gl_fill_rect(«m, layer, r, n[4]»).map(changed)
            }
            "frame" => {
                let pts = points(&[n[0], n[1], n[2], n[1], n[2], n[3], n[0], n[3], n[0], n[1]]);
                client.@@gl_fill_line(«m, layer, &pts, n[4]»).map(changed)
            }
            "line" => {
                let pts = points(&n[..n.len() - 1]);
                client.@@gl_fill_line(«m, layer, &pts, n[n.len() - 1]»).map(changed)
            }
            "flood" => client.@@gl_flood(«m, layer, Point { x: n[0], y: n[1] }, n[2]»).map(changed),
            "swap" | "show" => {
                let r = match extent {
                    Some(r) => r,
                    None => *extent.insert(client.@@gl_extent(«m»).unwrap()),
                };
                client.@@gl_read_rect(«m, layer, r»).and_then(|cells| {
                    if f[0] == "show" {
                        let rows: Vec<String> = cells
                            .chunks(r.w as usize)
                            .map(|row| row.iter().map(|v| v.to_string()).collect::<Vec<_>>().join(" "))
                            .collect();
                        return Ok(rows.join("\n"));
                    }
                    let (a, b) = (n[0], n[1]);
                    let swapped: Vec<i64> = cells.iter().map(|&v| if v == a { b } else if v == b { a } else { v }).collect();
                    client.@@gl_write_rect(«m, layer, r, &swapped»).map(changed)
                })
            }
            _ => continue,
        };
        match result {
            Ok(text) => writeln!(out, "{text}").unwrap(),
            Err(Error::OutOfBounds(_)) => out.push_str("outside\n"),
            Err(Error::Locked(_)) => out.push_str("locked\n"),
            Err(Error::Invalid(_)) => out.push_str("invalid\n"),
            Err(e) => panic!("{e}"),
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
