mod ledger;

use ledger::Error;
use std::collections::{HashMap, HashSet};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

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
    let (whole, frac) = text.split_once('.').unwrap_or((text, ""));
    if frac.len() as i64 > scale {
        return None;
    }
    let mut v: i64 = whole.parse().ok()?;
    for i in 0..scale as usize {
        v = v * 10 + frac.as_bytes().get(i).map_or(0, |b| i64::from(b - b'0'));
    }
    Some(v)
}

fn money(v: i64, scale: i64) -> String {
    if scale == 0 {
        return v.to_string();
    }
    let unit = 10i64.pow(scale as u32);
    let a = v.abs();
    let sign = if v < 0 { "-" } else { "" };
    format!("{sign}{}.{:0width$}", a / unit, a % unit, width = scale as usize)
}

struct Desk {
    client: ledger::Client,
    currency: HashMap<String, String>,
    scales: HashMap<String, i64>,
    trading: HashSet<String>,
}

impl Desk {
    fn code_of(&mut self, account: &str) -> Result<String, Error> {
        let code = match self.currency.get(account) {
            Some(code) => code.clone(),
            None => {
                let code = self.client.@@lg_account_currency(«account»)?;
                self.currency.insert(account.to_string(), code.clone());
                code
            }
        };
        if !self.scales.contains_key(&code) {
            let scale = self.client.@@lg_currency_scale(«&code»)?;
            self.scales.insert(code.clone(), scale);
        }
        Ok(code)
    }

    fn trading_account(&mut self, code: &str) -> Result<String, Error> {
        let name = format!("fx_{}", code.to_lowercase());
        if !self.trading.contains(&name) {
            if !self.client.@@lg_account_exists(«&name»)? {
                self.client.@@lg_open_account(«&name, "equity", code»)?;
            }
            self.trading.insert(name.clone());
        }
        Ok(name)
    }

    /// The text after "KEY: " and which count it adds to.
    fn transfer(&mut self, key: &str, day: &str, src: &str, dst: &str, text: &str) -> Result<(String, usize), Error> {
        match self.client.@@lg_entry_by_key(«key») {
            Ok(seq) => return Ok((format!("exists {seq}"), 2)),
            Err(Error::NotFound(_)) => {}
            Err(e) => return Err(e),
        }
        let a = self.code_of(src)?;
        let b = self.code_of(dst)?;
        let (sa, sb) = (self.scales[&a], self.scales[&b]);
        let amount = match parse_amount(text, sa) {
            Some(v) if v > 0 => v,
            _ => return Ok(("bad amount".to_string(), 1)),
        };
        let mut lines = vec![(src.to_string(), -amount)];
        let mut got = amount;
        if a != b {
            got = self.client.@@lg_convert(«&a, &b, amount»)?;
            if got == 0 {
                return Ok(("too small".to_string(), 1));
            }
            lines.push((self.trading_account(&a)?, amount));
            lines.push((self.trading_account(&b)?, -got));
        }
        lines.push((dst.to_string(), got));
        let draft = self.client.@@lg_new_draft(«"transfer"»)?;
        let posted = lines
            .iter()
            .try_for_each(|(account, v)| self.client.@@lg_draft_add(«draft, account, *v»))
            .and_then(|()| self.client.@@lg_post(«draft, key, day.replace('-', "").parse().unwrap_or(0)»));
        match posted {
            Ok(seq) => Ok((format!("posted {seq} {} {a} -> {} {b}", money(amount, sa), money(got, sb)), 0)),
            Err(e) => {
                self.client.@@lg_draft_discard(«draft»)?;
                Err(e)
            }
        }
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut desk = Desk { client: ledger::connect(), currency: HashMap::new(), scales: HashMap::new(), trading: HashSet::new() };
    let mut out = String::new();
    let mut counts = [0; 3];
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        if f.len() < 5 {
            continue;
        }
        let (msg, what) = desk.transfer(f[0], f[1], f[2], f[3], f[4]).unwrap_or_else(|e| (kind(&e).to_string(), 1));
        writeln!(out, "{}: {msg}", f[0]).unwrap();
        counts[what] += 1;
    }
    writeln!(out, "posted {} failed {} skipped {}", counts[0], counts[1], counts[2]).unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
