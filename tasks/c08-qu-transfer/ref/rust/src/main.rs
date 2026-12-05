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

enum Step<'a> {
    Withdrew(&'a str, Quantity),
    Deposited(&'a str, Quantity),
}

/// Runs one batch; on failure rolls it back and returns the move number and the error.
fn apply(client: &mut quant::Client, line: &str) -> Result<(), (usize, Error)> {
    let mut done: Vec<Step> = Vec::new();
    for (k, mv) in line.split("; ").enumerate() {
        let f: Vec<&str> = mv.split(' ').collect();
        let q = Quantity::new(f[2].parse().unwrap(), f[3]);
        let r = client.@@qu_withdraw(«f[0], &q»).and_then(|_| {
            done.push(Step::Withdrew(f[0], q.clone()));
            client.@@qu_deposit(«f[1], &q»)
        });
        if let Err(e) = r {
            for step in done.iter().rev() {
                match step {
                    Step::Withdrew(reg, q) => client.@@qu_deposit(«reg, q»),
                    Step::Deposited(reg, q) => client.@@qu_withdraw(«reg, q»),
                }
                .expect("undo cannot fail");
            }
            return Err((k + 1, e));
        }
        done.push(Step::Deposited(f[1], q));
    }
    Ok(())
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = quant::connect();
    let mut out = String::new();
    for (n, line) in input.lines().enumerate() {
        match apply(&mut client, line) {
            Ok(()) => writeln!(out, "batch {} ok", n + 1).unwrap(),
            Err((k, e)) => writeln!(out, "batch {} failed at move {k}: {}", n + 1, kind(&e)).unwrap(),
        }
    }
    let mut after = String::new();
    loop {
        let page = client.@@qu_registers(«"", &after, 100»).unwrap();
        for reg in &page {
            let q = client.@@qu_load(«reg»).unwrap();
            writeln!(out, "{reg} = {} {}", q.amount, q.unit).unwrap();
        }
        match page.last() {
            Some(last) if page.len() == 100 => after = last.clone(),
            _ => break,
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
