mod ledger;

use ledger::Error;
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

struct Txn<'a> {
    key: &'a str,
    day: &'a str,
    memo: &'a str,
    lines: Vec<(&'a str, &'a str)>,
}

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

/// Minor units, or None if the amount has more decimals than the scale.
fn parse_amount(text: &str, scale: i64) -> Option<i64> {
    let (neg, body) = match text.strip_prefix('-') {
        Some(rest) => (true, rest),
        None => (false, text),
    };
    let (whole, frac) = body.split_once('.').unwrap_or((body, ""));
    if frac.len() as i64 > scale {
        return None;
    }
    let mut v: i64 = whole.parse().ok()?;
    for i in 0..scale as usize {
        v = v * 10 + frac.as_bytes().get(i).map_or(0, |b| i64::from(b - b'0'));
    }
    Some(if neg { -v } else { v })
}

struct Batch {
    client: ledger::Client,
    currency: HashMap<String, String>,
    scales: HashMap<String, i64>,
}

enum Failure {
    Lib(Error),
    BadAmount,
}

impl From<Error> for Failure {
    fn from(e: Error) -> Self {
        Failure::Lib(e)
    }
}

impl Batch {
    fn amounts(&mut self, t: &Txn) -> Result<Vec<i64>, Failure> {
        let mut out = Vec::new();
        for &(account, text) in &t.lines {
            let code = match self.currency.get(account) {
                Some(code) => code.clone(),
                None => {
                    let code = self.client.@@lg_account_currency(«account»)?;
                    self.currency.insert(account.to_string(), code.clone());
                    code
                }
            };
            let scale = match self.scales.get(&code) {
                Some(&scale) => scale,
                None => {
                    let scale = self.client.@@lg_currency_scale(«&code»)?;
                    self.scales.insert(code, scale);
                    scale
                }
            };
            out.push(parse_amount(text, scale).ok_or(Failure::BadAmount)?);
        }
        Ok(out)
    }

    fn build(&mut self, draft: i64, t: &Txn, amounts: &[i64]) -> Result<i64, Error> {
        for (&(account, _), &amount) in t.lines.iter().zip(amounts) {
            self.client.@@lg_draft_add(«draft, account, amount»)?;
        }
        let date: i64 = t.day.replace('-', "").parse().unwrap_or(0);
        self.client.@@lg_post(«draft, t.key, date»)
    }

    fn post(&mut self, t: &Txn) -> Result<i64, Failure> {
        let amounts = self.amounts(t)?;
        let draft = self.client.@@lg_new_draft(«t.memo»)?;
        self.build(draft, t, &amounts).map_err(|e| {
            self.client.@@lg_draft_discard(«draft»).unwrap();
            Failure::Lib(e)
        })
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut batch: Vec<Txn> = Vec::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        match f.as_slice() {
            ["txn", key, day, memo, ..] => batch.push(Txn { key, day, memo, lines: Vec::new() }),
            ["end", ..] | [] => {}
            [account, amount, ..] => batch.last_mut().unwrap().lines.push((account, amount)),
            _ => {}
        }
    }
    let mut b = Batch { client: ledger::connect(), currency: HashMap::new(), scales: HashMap::new() };
    let mut out = String::new();
    let (mut posted, mut failed, mut skipped) = (0, 0, 0);
    for t in &batch {
        match b.client.@@lg_entry_by_key(«t.key») {
            Ok(seq) => {
                writeln!(out, "{}: exists {seq}", t.key).unwrap();
                skipped += 1;
                continue;
            }
            Err(Error::NotFound(_)) => {}
            Err(e) => {
                writeln!(out, "{}: {}", t.key, kind(&e)).unwrap();
                failed += 1;
                continue;
            }
        }
        match b.post(t) {
            Ok(seq) => {
                writeln!(out, "{}: posted {seq}", t.key).unwrap();
                posted += 1;
            }
            Err(f) => {
                let why = match f {
                    Failure::Lib(e) => kind(&e),
                    Failure::BadAmount => "bad amount",
                };
                writeln!(out, "{}: {why}", t.key).unwrap();
                failed += 1;
            }
        }
    }
    writeln!(out, "posted {posted} failed {failed} skipped {skipped}").unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
