mod ledger;

use ledger::Error;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const TRIES: usize = 3;

fn kind(e: &Error) -> &'static str {
    match e {
        Error::Invalid(_) => "invalid",
        Error::NotFound(_) => "not_found",
        Error::Conflict(_) => "conflict",
        Error::Unbalanced(_) => "unbalanced",
        Error::Closed(_) => "closed",
        Error::Retryable(_) => "retryable",
    }
}

/// Posts the draft, retrying while the store says to: the sequence number and
/// the posts made, or None if every post was retryable.
fn post(c: &mut ledger::Client, draft: i64, key: &str, date: i64) -> Result<Option<(i64, usize)>, Error> {
    for n in 1..=TRIES {
        match c.@@lg_post(«draft, key, date») {
            Ok(seq) => return Ok(Some((seq, n))),
            Err(Error::Retryable(_)) => {}
            Err(e) => return Err(e),
        }
    }
    Ok(None)
}

/// The text after "ID: " and which count it adds to: 0 posted, 1 seen, 2 failed.
fn sync(c: &mut ledger::Client, f: &[&str]) -> Result<(String, usize), Error> {
    let key = format!("feed:{}", f[0]);
    match c.@@lg_entry_by_key(«&key») {
        Ok(seq) => return Ok((format!("seen {seq}"), 1)),
        Err(Error::NotFound(_)) => {}
        Err(e) => return Err(e),
    }
    let amount: i64 = f[4].parse().unwrap_or(0);
    let date: i64 = f[1].replace('-', "").parse().unwrap_or(0);
    let draft = c.@@lg_new_draft(«f[5]»)?;
    let posted = c
        .@@lg_draft_add(«draft, f[2], amount»)
        .and_then(|()| c.@@lg_draft_add(«draft, f[3], -amount»))
        .and_then(|()| post(c, draft, &key, date));
    match posted {
        Ok(Some((seq, n))) => Ok((format!("posted {seq} tries {n}"), 0)),
        // A retryable failure may hide a commit, and only the key can tell.
        Ok(None) => match c.@@lg_entry_by_key(«&key») {
            Ok(seq) => Ok((format!("posted {seq} tries {TRIES}"), 0)),
            Err(Error::NotFound(_)) => {
                c.@@lg_draft_discard(«draft»)?;
                Ok(("gave up".to_string(), 2))
            }
            Err(e) => Err(e),
        },
        Err(e) => {
            c.@@lg_draft_discard(«draft»)?;
            Err(e)
        }
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut c = ledger::connect();
    let mut out = String::new();
    let mut counts = [0; 3];
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        if f.len() < 6 {
            continue;
        }
        let (msg, what) = sync(&mut c, &f).unwrap_or_else(|e| (kind(&e).to_string(), 2));
        writeln!(out, "{}: {msg}", f[0]).unwrap();
        counts[what] += 1;
    }
    writeln!(out, "posted {} seen {} failed {}", counts[0], counts[1], counts[2]).unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
