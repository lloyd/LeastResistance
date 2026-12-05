mod gridline;

use gridline::{Client, Error, Point, Rect};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

struct Session<'a> {
    client: Client,
    m: &'a str,
    layer: &'a str,
    trail: &'a str,
    wall: i64,
    extent: Option<Rect>,
}

impl Session<'_> {
    fn command(&mut self, f: &[&str]) -> Result<String, Error> {
        let n: Vec<i64> = f[1..].iter().map(|v| v.parse().unwrap()).collect();
        let (m, layer, trail, wall) = (self.m, self.layer, self.trail, self.wall);
        let client = &mut self.client;
        if f[0] == "trail" {
            let extent = match self.extent {
                Some(r) => r,
                None => *self.extent.insert(client.@@gl_extent(«m»)?),
            };
            let bare = client.@@gl_count(«m, trail, extent, 0»)?;
            return Ok(format!("trail {}", extent.w * extent.h - bare));
        }
        let a = Point { x: n[0], y: n[1] };
        let b = Point { x: n[2], y: n[3] };
        match f[0] {
            "dist" => {
                let mut d = Vec::new();
                for k in ["manhattan", "chebyshev", "euclid2"] {
                    d.push(client.@@gl_distance(«a, b, k»)?);
                }
                Ok(format!("manhattan {} chebyshev {} euclid2 {}", d[0], d[1], d[2]))
            }
            "steps" => client.@@gl_steps(«m, layer, a, b, wall»).map(|s| s.to_string()),
            "look" => match client.@@gl_first_hit(«m, layer, a, b, wall») {
                Ok(p) => Ok(format!("hit {} {}", p.x, p.y)),
                Err(Error::NotFound(_)) => Ok("clear".to_string()),
                Err(e) => Err(e),
            },
            "walk" => {
                let route = client.@@gl_route(«m, layer, a, b, wall»)?;
                let cost = client.@@gl_path_cost(«m, layer, &route»)?;
                let head = format!("steps {} cost {cost}", route.len() - 1);
                match client.@@gl_fill_line(«m, trail, &route, n[4]») {
                    Ok(k) => Ok(format!("{head} marked {k}")),
                    Err(Error::Locked(_)) => Ok(format!("{head} locked")),
                    Err(e) => Err(e),
                }
            }
            _ => Ok(String::new()),
        }
    }
}

/// Whether the trail layer had to be added, or None when the layer to
/// read is missing.
fn open(client: &mut Client, m: &str, layer: &str, trail: &str) -> Result<Option<bool>, Error> {
    if !client.@@gl_has_layer(«m, layer»)? {
        return Ok(None);
    }
    if client.@@gl_has_layer(«m, trail»)? {
        return Ok(Some(false));
    }
    client.@@gl_add_layer(«m, trail, 0»)?;
    Ok(Some(true))
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines().filter(|l| !l.trim().is_empty());
    let head: Vec<&str> = lines.next().unwrap().split_whitespace().collect();
    let mut s = Session {
        client: gridline::connect(),
        m: head[1],
        layer: head[2],
        trail: head[4],
        wall: head[3].parse().unwrap(),
        extent: None,
    };
    let mut out = String::new();
    match open(&mut s.client, s.m, s.layer, s.trail) {
        Ok(Some(added)) => {
            if added {
                out.push_str("new trail\n");
            }
        }
        Ok(None) => {
            println!("no layer");
            return;
        }
        Err(Error::NotFound(_)) => {
            println!("no map");
            return;
        }
        Err(e) => panic!("{e}"),
    }
    for line in lines {
        let f: Vec<&str> = line.split_whitespace().collect();
        let text = match s.command(&f) {
            Ok(t) => t,
            Err(Error::OutOfBounds(_)) => "outside".to_string(),
            Err(Error::Unreachable(_)) => "unreachable".to_string(),
            Err(Error::Invalid(_)) => "invalid".to_string(),
            Err(e) => panic!("{e}"),
        };
        writeln!(out, "{text}").unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
