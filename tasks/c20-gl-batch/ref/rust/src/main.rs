mod gridline;

use gridline::{Client, Error, Point, Rect};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const TRIES: usize = 3;

fn rect(n: &[i64]) -> Rect {
    Rect { x: n[0].min(n[2]), y: n[1].min(n[3]), w: (n[2] - n[0]).abs() + 1, h: (n[3] - n[1]).abs() + 1 }
}

fn word(e: &Error) -> &'static str {
    match e {
        Error::Invalid(_) => "invalid",
        Error::NotFound(_) => "not_found",
        Error::Conflict(_) => "conflict",
        Error::OutOfBounds(_) => "outside",
        Error::Busy(_) => "busy",
        Error::Locked(_) => "locked",
        Error::Unreachable(_) => "unreachable",
        Error::Full(_) => "full",
    }
}

/// One batch command as one write call; how many cells it changed.
fn apply(client: &mut Client, m: &str, layer: &str, f: &[&str]) -> Result<i64, Error> {
    let n: Vec<i64> = f[1..].iter().map(|v| v.parse().unwrap()).collect();
    match f[0] {
        "set" => client.@@gl_set(«m, layer, Point { x: n[0], y: n[1] }, n[2]»).map(|was| i64::from(was != n[2])),
        "fill" => client.@@gl_fill_rect(«m, layer, rect(&n), n[4]»),
        "flood" => client.@@gl_flood(«m, layer, Point { x: n[0], y: n[1] }, n[2]»),
        "recolor" => client.@@gl_replace(«m, layer, rect(&n), n[4], n[5]»),
        "bump" => client.@@gl_shift(«m, layer, rect(&n), n[4]»),
        "paste" => client.@@gl_copy_rect(«m, layer, rect(&n), layer, Point { x: n[4], y: n[5] }»),
        _ => {
            let pts: Vec<Point> = n[..n.len() - 1].chunks(2).map(|c| Point { x: c[0], y: c[1] }).collect();
            client.@@gl_fill_line(«m, layer, &pts, n[n.len() - 1]»)
        }
    }
}

/// Applies every command or none; the line to print.
fn run_batch(client: &mut Client, m: &str, layer: &str, body: &[Vec<&str>]) -> Result<String, Error> {
    let scratch = format!("{layer}_undo");
    match client.@@gl_clone_layer(«m, layer, &scratch») {
        Err(Error::NotFound(_)) => return Ok("no layer".to_string()),
        other => other?,
    }
    let mut total = 0;
    for (k, f) in body.iter().enumerate() {
        let mut tries = 0;
        let failed = loop {
            tries += 1;
            match apply(client, m, layer, f) {
                Ok(v) => {
                    total += v;
                    break None;
                }
                Err(Error::Busy(_)) if tries < TRIES => {}
                Err(e) => break Some(e),
            }
        };
        if let Some(e) = failed {
            client.@@gl_drop_layer(«m, layer»)?;
            client.@@gl_rename_layer(«m, &scratch, layer»)?;
            return Ok(format!("undone at {} {}", k + 1, word(&e)));
        }
    }
    client.@@gl_drop_layer(«m, &scratch»)?;
    Ok(format!("done {total}"))
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let lines: Vec<Vec<&str>> =
        input.lines().map(|l| l.split_whitespace().collect::<Vec<_>>()).filter(|f| !f.is_empty()).collect();
    let m = lines[0][1];
    let mut client = gridline::connect();
    let extent = match client.@@gl_extent(«m») {
        Ok(r) => r,
        Err(Error::NotFound(_)) => {
            println!("no map");
            return;
        }
        Err(e) => panic!("{e}"),
    };
    let mut out = String::new();
    let mut i = 1;
    while i < lines.len() {
        let mut j = i + 1;
        while lines[j][0] != "end" {
            j += 1;
        }
        let text = run_batch(&mut client, m, lines[i][1], &lines[i + 1..j]).unwrap();
        writeln!(out, "{text}").unwrap();
        i = j + 1;
    }
    for layer in client.@@gl_layers(«m»).unwrap() {
        let sum = client.@@gl_sum(«m, &layer, extent»).unwrap();
        writeln!(out, "{layer} {sum}").unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
