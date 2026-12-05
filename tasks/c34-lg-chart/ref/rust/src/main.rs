mod ledger;

use ledger::Error;
use std::collections::hash_map::Entry;
use std::collections::{BTreeMap, HashMap};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const TYPES: [&str; 5] = ["asset", "liability", "equity", "income", "expense"];

fn money(v: i64, scale: i64) -> String {
    if scale == 0 {
        return v.to_string();
    }
    let unit = 10i64.pow(scale as u32);
    let a = v.abs();
    let sign = if v < 0 { "-" } else { "" };
    format!("{sign}{}.{:0width$}", a / unit, a % unit, width = scale as usize)
}

struct Chart {
    client: ledger::Client,
    scales: HashMap<String, i64>,
    out: String,
}

impl Chart {
    fn children(&mut self, parent: &str) -> Vec<String> {
        let mut names = Vec::new();
        let mut after = String::new();
        loop {
            let page = self.client.@@lg_children(«parent, &after, 100»).unwrap();
            let full = page.len() == 100;
            if let Some(last) = page.last() {
                after = last.clone();
            }
            names.extend(page);
            if !full {
                return names;
            }
        }
    }

    fn show(&mut self, name: &str, depth: usize, code: &str, as_of: i64) -> i64 {
        let total = self.client.@@lg_rollup(«name, as_of»).unwrap();
        let mark = if self.client.@@lg_account_closed(«name»).unwrap() { " closed" } else { "" };
        let amount = money(total, self.scales[code]);
        writeln!(self.out, "{}{name} {amount} {code}{mark}", "  ".repeat(depth)).unwrap();
        for child in self.children(name) {
            self.show(&child, depth + 1, code, as_of);
        }
        total
    }

    fn tree(&mut self, name: &str, as_of: i64) -> Result<(String, i64), Error> {
        let code = self.client.@@lg_account_currency(«name»)?;
        if let Entry::Vacant(slot) = self.scales.entry(code.clone()) {
            slot.insert(self.client.@@lg_currency_scale(«&code»)?);
        }
        let total = self.show(name, 0, &code, as_of);
        Ok((code, total))
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut ch = Chart { client: ledger::connect(), scales: HashMap::new(), out: String::new() };
    let last = ch.client.@@lg_last_seq().unwrap();
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        if f.is_empty() {
            continue;
        }
        let as_of = if f[0] == "last" { Some(last) } else { f[0].parse::<i64>().ok().filter(|n| (0..=last).contains(n)) };
        let Some(as_of) = as_of else {
            writeln!(ch.out, "as of {}: invalid", f[0]).unwrap();
            continue;
        };
        writeln!(ch.out, "as of {as_of}").unwrap();
        if let Some(root) = f.get(1) {
            match ch.tree(root, as_of) {
                Ok(_) => {}
                Err(Error::Invalid(_)) => writeln!(ch.out, "{root}: invalid").unwrap(),
                Err(Error::NotFound(_)) => writeln!(ch.out, "{root}: not found").unwrap(),
                Err(e) => panic!("{e}"),
            }
            continue;
        }
        let mut totals: BTreeMap<(usize, String), i64> = BTreeMap::new();
        for name in ch.children("") {
            let kind = ch.client.@@lg_account_type(«&name»).unwrap();
            let (code, total) = ch.tree(&name, as_of).unwrap();
            let rank = TYPES.iter().position(|t| *t == kind).unwrap();
            *totals.entry((rank, code)).or_default() += total;
        }
        for ((rank, code), total) in &totals {
            writeln!(ch.out, "total {} {code} {}", TYPES[*rank], money(*total, ch.scales[code])).unwrap();
        }
    }
    io::stdout().write_all(ch.out.as_bytes()).unwrap();
}
