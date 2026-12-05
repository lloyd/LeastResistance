mod gridline;

use gridline::{Error, Point, Rect};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

/// The rect between two corners given in any order.
fn rect(n: &[i64]) -> Rect {
    Rect { x: n[0].min(n[2]), y: n[1].min(n[3]), w: (n[2] - n[0]).abs() + 1, h: (n[3] - n[1]).abs() + 1 }
}

fn corners(r: Rect) -> String {
    format!("{} {} {} {}", r.x, r.y, r.x + r.w - 1, r.y + r.h - 1)
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines().filter(|l| !l.trim().is_empty());
    let head: Vec<String> = lines.next().unwrap().split_whitespace().map(String::from).collect();
    let (m, layer) = (head[1].as_str(), head[2].as_str());
    let mut client = gridline::connect();
    match client.@@gl_has_layer(«m, layer») {
        Ok(true) => {}
        Ok(false) => {
            println!("no layer");
            return;
        }
        Err(Error::NotFound(_)) => {
            println!("no map");
            return;
        }
        Err(e) => panic!("{e}"),
    }

    let mut out = String::new();
    for line in lines {
        let f: Vec<&str> = line.split_whitespace().collect();
        let n: Vec<i64> = f[1..].iter().map(|s| s.parse().unwrap()).collect();
        let result: Result<String, Error> = match f[0] {
            "at" => client.@@gl_get(«m, layer, Point { x: n[0], y: n[1] }»).map(|v| v.to_string()),
            "box" => {
                let r = rect(&n);
                client.@@gl_sum(«m, layer, r»).and_then(|s| {
                    let (lo, hi) = client.@@gl_extrema(«m, layer, r»)?;
                    Ok(format!("sum {s} min {lo} max {hi}"))
                })
            }
            "where" => match client.@@gl_bounds(«m, layer, n[0]») {
                Ok(r) => Ok(corners(r)),
                Err(Error::NotFound(_)) => Ok("none".to_string()),
                Err(e) => Err(e),
            },
            "region" => {
                let p = Point { x: n[0], y: n[1] };
                client.@@gl_region_size(«m, layer, p»).and_then(|size| {
                    let r = client.@@gl_region_bounds(«m, layer, p»)?;
                    Ok(format!("{size} in {}", corners(r)))
                })
            }
            "sight" => {
                let (a, b) = (Point { x: n[0], y: n[1] }, Point { x: n[2], y: n[3] });
                match client.@@gl_first_hit(«m, layer, a, b, n[4]») {
                    Ok(p) => Ok(format!("blocked at {} {}", p.x, p.y)),
                    Err(Error::NotFound(_)) => Ok("clear".to_string()),
                    Err(e) => Err(e),
                }
            }
            "cost" => {
                let pts: Vec<Point> = n.chunks(2).map(|c| Point { x: c[0], y: c[1] }).collect();
                client.@@gl_path_cost(«m, layer, &pts»).map(|v| v.to_string())
            }
            _ => continue,
        };
        match result {
            Ok(text) => writeln!(out, "{text}").unwrap(),
            Err(Error::OutOfBounds(_)) => out.push_str("outside\n"),
            Err(e) => panic!("{e}"),
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
