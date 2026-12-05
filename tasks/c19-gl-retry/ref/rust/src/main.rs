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
        Error::NotFound(_) => "missing",
        Error::Conflict(_) => "conflict",
        Error::OutOfBounds(_) => "outside",
        Error::Busy(_) => "busy",
        Error::Locked(_) => "locked",
        Error::Unreachable(_) => "unreachable",
        Error::Full(_) => "full",
    }
}

/// Runs writes, trying each again at once while it is busy, and counts the calls.
struct Writer {
    client: Client,
    calls: usize,
    busy: usize,
}

impl Writer {
    fn write(&mut self, mut f: impl FnMut(&mut Client) -> Result<i64, Error>) -> Result<i64, Error> {
        let mut tries = 0;
        loop {
            self.calls += 1;
            tries += 1;
            match f(&mut self.client) {
                Err(Error::Busy(m)) => {
                    self.busy += 1;
                    if tries == TRIES {
                        return Err(Error::Busy(m));
                    }
                }
                other => return other,
            }
        }
    }

    fn command(&mut self, m: &str, f: &[&str]) -> Result<String, Error> {
        let layer = f[1];
        let n: Vec<i64> = f[2..].iter().filter_map(|v| v.parse().ok()).collect();
        let changed = match f[0] {
            "set" => {
                let p = Point { x: n[0], y: n[1] };
                return self.write(|c| c.@@gl_set(«m, layer, p, n[2]»)).map(|v| format!("was {v}"));
            }
            "move" => return self.relocate(m, layer, rect(&n[..4]), Point { x: n[4], y: n[5] }),
            "fill" => self.write(|c| c.@@gl_fill_rect(«m, layer, rect(&n[..4]), n[4]»))?,
            "flood" => self.write(|c| c.@@gl_flood(«m, layer, Point { x: n[0], y: n[1] }, n[2]»))?,
            "recolor" => self.write(|c| c.@@gl_replace(«m, layer, rect(&n[..4]), n[4], n[5]»))?,
            "bump" => self.write(|c| c.@@gl_shift(«m, layer, rect(&n[..4]), n[4]»))?,
            "copy" => self.write(|c| c.@@gl_copy_rect(«m, layer, rect(&n[..4]), f[6], Point { x: n[4], y: n[5] }»))?,
            _ => return Ok(String::new()),
        };
        Ok(format!("changed {changed}"))
    }

    fn relocate(&mut self, m: &str, layer: &str, src: Rect, at: Point) -> Result<String, Error> {
        let vals = self.client.@@gl_read_rect(«m, layer, src»)?;
        let moved = self.write(|c| c.@@gl_copy_rect(«m, layer, src, layer, at»))?;
        let mut left = Vec::with_capacity(vals.len());
        for y in src.y..src.y + src.h {
            for x in src.x..src.x + src.w {
                let inside = at.x <= x && x < at.x + src.w && at.y <= y && y < at.y + src.h;
                left.push(if inside { vals[((y - at.y) * src.w + x - at.x) as usize] } else { 0 });
            }
        }
        Ok(match self.write(|c| c.@@gl_write_rect(«m, layer, src, &left»)) {
            Ok(k) => format!("moved {moved} cleared {k}"),
            Err(e) => format!("moved {moved} then {}", word(&e)),
        })
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines().filter(|l| !l.trim().is_empty());
    let m = lines.next().unwrap().split_whitespace().nth(1).unwrap().to_string();
    let mut w = Writer { client: gridline::connect(), calls: 0, busy: 0 };
    let mut out = String::new();
    for line in lines {
        let f: Vec<&str> = line.split_whitespace().collect();
        match w.command(&m, &f) {
            Ok(text) => writeln!(out, "{text}").unwrap(),
            Err(e) => writeln!(out, "{}", word(&e)).unwrap(),
        }
    }
    writeln!(out, "attempts {} busy {}", w.calls, w.busy).unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
