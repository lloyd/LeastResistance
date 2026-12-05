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

struct Block {
    seq: i64,
    key: String,
    date: i64,
    lines: Vec<(String, i64)>,
}

/// The call's result, retried while the store says to; after the last try the
/// key tells whether one committed. None if none did.
fn retried(
    c: &mut ledger::Client,
    key: &str,
    mut call: impl FnMut(&mut ledger::Client) -> Result<i64, Error>,
) -> Result<Option<i64>, Error> {
    for _ in 0..TRIES {
        match call(c) {
            Err(Error::Retryable(_)) => {}
            other => return other.map(Some),
        }
    }
    lookup(c, key)
}

fn lookup(c: &mut ledger::Client, key: &str) -> Result<Option<i64>, Error> {
    match c.@@lg_entry_by_key(«key») {
        Ok(seq) => Ok(Some(seq)),
        Err(Error::NotFound(_)) => Ok(None),
        Err(e) => Err(e),
    }
}

/// The text after "KEY: " and which count it adds to: 0 fixed, 1 failed, 2 already.
fn fix(c: &mut ledger::Client, b: &Block) -> Result<(String, usize), Error> {
    if let Some(done) = lookup(c, &b.key)? {
        return Ok((format!("already {done}"), 2));
    }
    let memo = c.@@lg_entry_memo(«b.seq»)?;
    let draft = c.@@lg_new_draft(«&memo»)?;
    let rev_key = format!("{}:rev", b.key);
    let rev = b
        .lines
        .iter()
        .try_for_each(|(account, v)| c.@@lg_draft_add(«draft, account, *v»))
        .and_then(|()| retried(c, &rev_key, |c| c.@@lg_reverse(«b.seq, &rev_key, b.date»)));
    let rev = match rev {
        Ok(Some(rev)) => rev,
        Ok(None) => {
            c.@@lg_draft_discard(«draft»)?;
            return Ok(("gave up".to_string(), 1));
        }
        Err(e) => {
            c.@@lg_draft_discard(«draft»)?;
            return Err(e);
        }
    };
    let why = match retried(c, &b.key, |c| c.@@lg_post(«draft, &b.key, b.date»)) {
        Ok(Some(made)) => return Ok((format!("reversed {} as {rev} posted {made}", b.seq), 0)),
        Ok(None) => "retryable",
        Err(e) => kind(&e),
    };
    c.@@lg_draft_discard(«draft»)?;
    let undo_key = format!("{}:undo", b.key);
    match retried(c, &undo_key, |c| c.@@lg_reverse(«rev, &undo_key, b.date»)) {
        Ok(Some(_)) => Ok((format!("rolled back {why}"), 1)),
        _ => Ok((format!("rollback failed {why}"), 1)),
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut blocks: Vec<Block> = Vec::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        match f.as_slice() {
            ["fix", seq, key, day, ..] => blocks.push(Block {
                seq: seq.parse().unwrap_or(0),
                key: (*key).to_string(),
                date: day.replace('-', "").parse().unwrap_or(0),
                lines: Vec::new(),
            }),
            [account, amount, ..] => {
                if let Some(b) = blocks.last_mut() {
                    b.lines.push(((*account).to_string(), amount.parse().unwrap_or(0)));
                }
            }
            _ => {}
        }
    }
    let mut c = ledger::connect();
    let mut out = String::new();
    let mut counts = [0; 3];
    for b in &blocks {
        let (msg, what) = fix(&mut c, b).unwrap_or_else(|e| (kind(&e).to_string(), 1));
        writeln!(out, "{}: {msg}", b.key).unwrap();
        counts[what] += 1;
    }
    writeln!(out, "fixed {} failed {} already {}", counts[0], counts[1], counts[2]).unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
