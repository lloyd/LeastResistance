mod ledger;

use ledger::Error;
use std::collections::{BTreeMap, HashMap};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const RETAINED: &str = "equity:retained";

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

fn money(v: i64, scale: i64) -> String {
    if scale == 0 {
        return v.to_string();
    }
    let unit = 10i64.pow(scale as u32);
    let a = v.abs();
    let sign = if v < 0 { "-" } else { "" };
    format!("{sign}{}.{:0width$}", a / unit, a % unit, width = scale as usize)
}

fn last_day(period: i64) -> i64 {
    let (y, m) = (period / 100, period % 100);
    match m {
        2 if y % 4 == 0 && (y % 100 != 0 || y % 400 == 0) => 29,
        2 => 28,
        4 | 6 | 9 | 11 => 30,
        _ => 31,
    }
}

struct Closer {
    client: ledger::Client,
    code: String,
    scale: i64,
    types: HashMap<String, String>,
    currency: HashMap<String, String>,
}

impl Closer {
    /// Whether the account's lines go into the closing entry.
    fn counts(&mut self, account: &str) -> Result<bool, Error> {
        let t = match self.types.get(account) {
            Some(t) => t.clone(),
            None => {
                let t = self.client.@@lg_account_type(«account»)?;
                self.types.insert(account.to_string(), t.clone());
                t
            }
        };
        if t != "income" && t != "expense" {
            return Ok(false);
        }
        let code = match self.currency.get(account) {
            Some(code) => code.clone(),
            None => {
                let code = self.client.@@lg_account_currency(«account»)?;
                self.currency.insert(account.to_string(), code.clone());
                code
            }
        };
        Ok(code == self.code)
    }

    /// The nonzero sums by account, in ascending order of name.
    fn sums(&mut self, period: i64) -> Result<BTreeMap<String, i64>, Error> {
        let mut net: BTreeMap<String, i64> = BTreeMap::new();
        let mut after = 0;
        loop {
            let page = self.client.@@lg_entries_dated(«period * 100 + 1, period * 100 + 31, after, 100»)?;
            for &seq in &page {
                for (account, v) in self.client.@@lg_entry_lines(«seq»)? {
                    if self.counts(&account)? {
                        *net.entry(account).or_insert(0) += v;
                    }
                }
            }
            if page.len() < 100 {
                break;
            }
            after = page[page.len() - 1];
        }
        net.retain(|_, v| *v != 0);
        Ok(net)
    }

    fn post(&mut self, period: i64, key: &str) -> Result<String, Error> {
        let net = self.sums(period)?;
        if net.is_empty() {
            return Ok("no entry".to_string());
        }
        let total: i64 = net.values().sum();
        let draft = self.client.@@lg_new_draft(«"closing"»)?;
        let mut posted = net.iter().try_for_each(|(account, v)| self.client.@@lg_draft_add(«draft, account, -v»));
        if posted.is_ok() && total != 0 {
            posted = self.client.@@lg_draft_add(«draft, RETAINED, total»);
        }
        match posted.and_then(|()| self.client.@@lg_post(«draft, key, period * 100 + last_day(period)»)) {
            Ok(seq) => Ok(format!("entry {seq} profit {} {}", money(-total, self.scale), self.code)),
            Err(e) => {
                self.client.@@lg_draft_discard(«draft»)?;
                Err(e)
            }
        }
    }

    fn close(&mut self, period: i64) -> Result<String, Error> {
        if self.client.@@lg_period_closed(«period»)? {
            return Ok("already closed".to_string());
        }
        let key = format!("close:{period}");
        let msg = match self.client.@@lg_entry_by_key(«&key») {
            Ok(seq) => format!("entry {seq} exists"),
            Err(Error::NotFound(_)) => self.post(period, &key)?,
            Err(e) => return Err(e),
        };
        self.client.@@lg_close_period(«period»)?;
        Ok(msg)
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = ledger::connect();
    let mut out = String::new();
    let found = client.@@lg_account_currency(«RETAINED»).and_then(|code| {
        let scale = client.@@lg_currency_scale(«&code»)?;
        Ok((code, scale))
    });
    match found {
        Err(e) => writeln!(out, "{RETAINED}: {}", kind(&e)).unwrap(),
        Ok((code, scale)) => {
            let mut closer = Closer { client, code, scale, types: HashMap::new(), currency: HashMap::new() };
            for text in input.split_whitespace() {
                let msg = closer.close(text.parse().unwrap_or(0)).unwrap_or_else(|e| kind(&e).to_string());
                writeln!(out, "{text}: {msg}").unwrap();
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
