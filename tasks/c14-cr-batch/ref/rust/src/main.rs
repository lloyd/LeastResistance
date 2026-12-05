mod cronicle;

use cronicle::{Client, Error};
use std::io::{self, Read, Write};

const ATTEMPTS: u32 = 3;

/// A finished step: the start a moved booking had, or None for a new booking.
type Done = (i64, Option<i64>);

fn num(s: &str) -> i64 {
    s.parse().unwrap()
}

fn write<T>(client: &mut Client, tries: u32, mut op: impl FnMut(&mut Client) -> Result<T, Error>) -> Result<T, Error> {
    let mut k = 1;
    loop {
        match op(client) {
            Err(Error::Refused(_)) if k < tries => k += 1,
            r => return r,
        }
    }
}

fn step(client: &mut Client, f: &[&str], log: &mut Vec<Done>) -> Result<String, Error> {
    let d = client.@@cr_parse_date(«f[2]»)?;
    let t = client.@@cr_parse_time(«f[3]»)?;
    let start = client.@@cr_stamp(«d, t»)?;
    if f[0] == "book" {
        let (res, stop, who) = (f[1], start + num(f[4]), f[5]);
        let id = write(client, ATTEMPTS, |c| c.@@cr_book(«res, start, stop, who»))?;
        log.push((id, None));
        return Ok(format!("#{id}"));
    }
    let id = num(f[1]);
    let old = client.@@cr_booking(«id»)?.start;
    write(client, ATTEMPTS, |c| c.@@cr_move(«id, start»))?;
    log.push((id, Some(old)));
    Ok(format!("~{id}"))
}

fn undo(client: &mut Client, log: &[Done]) {
    for &(id, old) in log.iter().rev() {
        let r = match old {
            None => client.@@cr_cancel(«id»),
            Some(old) => write(client, u32::MAX, |c| c.@@cr_move(«id, old»)),
        };
        r.unwrap();
    }
}

fn batch(client: &mut Client, n: usize, steps: &[Vec<&str>]) -> String {
    let mut log = Vec::new();
    let mut words = Vec::new();
    for (k, f) in steps.iter().enumerate() {
        let reason = match step(client, f, &mut log) {
            Ok(word) => {
                words.push(word);
                continue;
            }
            Err(Error::Invalid(_)) => "invalid",
            Err(Error::NotFound(_)) => "missing",
            Err(Error::Blocked(_)) => "blocked",
            Err(Error::Conflict(_)) => "taken",
            Err(Error::Refused(_)) => "refused",
            Err(e) => panic!("{e}"),
        };
        undo(client, &log);
        return format!("batch {n} failed at step {}: {reason}", k + 1);
    }
    format!("batch {n} ok: {}", words.join(" "))
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = cronicle::connect();
    let mut out = String::new();
    let mut n = 0;
    let mut steps: Option<Vec<Vec<&str>>> = None;
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        if f == ["batch"] {
            steps = Some(Vec::new());
        } else if f == ["end"] {
            if let Some(s) = steps.take() {
                n += 1;
                out.push_str(&batch(&mut client, n, &s));
                out.push('\n');
            }
        } else if let Some(s) = steps.as_mut().filter(|_| !f.is_empty()) {
            s.push(f);
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
