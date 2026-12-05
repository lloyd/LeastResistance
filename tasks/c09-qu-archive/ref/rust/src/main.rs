mod quant;

use quant::Error;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const ATTEMPTS: usize = 3;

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

fn archive(client: &mut quant::Client, series: &str, unit: &str, reg: &str) -> Result<String, Error> {
    let q = client.@@qu_load(«reg»)?;
    let v = client.@@qu_convert(«&q, unit, "nearest"»)?;
    let index = client.@@qu_record(«series, &v»)?;
    let mut attempt = 1;
    loop {
        match client.@@qu_clear(«reg») {
            Ok(()) => return Ok(format!("{reg}: archived as {series}[{index}] = {} {}", v.amount, v.unit)),
            Err(Error::Busy(_)) if attempt < ATTEMPTS => attempt += 1,
            Err(e) => {
                client.@@qu_truncate(«series, index»)?;
                return Err(e);
            }
        }
    }
}

fn matching(client: &mut quant::Client, prefix: &str) -> Vec<String> {
    let mut names: Vec<String> = Vec::new();
    loop {
        let after = names.last().cloned().unwrap_or_default();
        let page = client.@@qu_registers(«prefix, &after, 100»).unwrap();
        let full = page.len() == 100;
        names.extend(page);
        if !full {
            return names;
        }
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines();
    let head: Vec<&str> = lines.next().unwrap().split(' ').collect();
    let (series, unit) = (head[1], head[2]);
    let mut client = quant::connect();
    if let Err(e) = client.@@qu_dimension_of(«unit») {
        println!("{unit}: {}", kind(&e));
        return;
    }
    let mut out = String::new();
    for line in lines {
        let names = match line.strip_suffix('*') {
            Some(prefix) => {
                let names = matching(&mut client, prefix);
                if names.is_empty() {
                    writeln!(out, "{line}: none").unwrap();
                }
                names
            }
            None => vec![line.to_string()],
        };
        for reg in &names {
            match archive(&mut client, series, unit, reg) {
                Ok(text) => writeln!(out, "{text}").unwrap(),
                Err(e) => writeln!(out, "{reg}: {}", kind(&e)).unwrap(),
            }
        }
    }
    let n = match client.@@qu_series_length(«series») {
        Ok(n) => n,
        Err(Error::NotFound(_)) => 0,
        Err(e) => panic!("{e}"),
    };
    writeln!(out, "{series}: {n} readings").unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
