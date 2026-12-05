mod quant;

use quant::{Error, Quantity};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn kind(e: &Error) -> &'static str {
    match e {
        Error::Invalid(_) => "invalid",
        Error::NotFound(_) => "not_found",
        Error::Conflict(_) => "conflict",
        Error::Denied(_) => "denied",
        Error::Busy(_) => "busy",
        Error::Mismatch(_) => "mismatch",
        Error::Inexact(_) => "inexact",
        Error::Insufficient(_) => "insufficient",
        Error::Overflow(_) => "overflow",
        Error::Full(_) => "full",
    }
}

fn report(client: &mut quant::Client, name: &str, unit: &str, mode: &str) -> Result<String, Error> {
    let mut readings: Vec<Quantity> = Vec::new();
    loop {
        let page = client.@@qu_readings(«name, readings.len() as i64, 100»)?;
        let n = page.len();
        readings.extend(page);
        if n < 100 {
            break;
        }
    }
    let Some(first) = readings.first() else {
        return Ok(format!("{name}: n=0"));
    };
    let mut total = client.@@qu_convert(«first, unit, mode»)?;
    let (mut lo, mut hi) = (first, first);
    for r in &readings[1..] {
        let v = client.@@qu_convert(«r, unit, mode»)?;
        total = client.@@qu_add(«&total, &v»)?;
        if client.@@qu_compare(«r, lo»)? < 0 {
            lo = r;
        } else if client.@@qu_compare(«r, hi»)? > 0 {
            hi = r;
        }
    }
    Ok(format!(
        "{name}: n={} sum={} {} min={} {} max={} {}",
        readings.len(),
        total.amount,
        total.unit,
        lo.amount,
        lo.unit,
        hi.amount,
        hi.unit
    ))
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = quant::connect();
    let mut out = String::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split(' ').collect();
        let (name, unit, mode) = (f[0], f[1], f[2]);
        match report(&mut client, name, unit, mode) {
            Ok(text) => writeln!(out, "{text}").unwrap(),
            Err(e) => writeln!(out, "{name}: {}", kind(&e)).unwrap(),
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
