mod ledger;

use ledger::Error;
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn money(v: i64, scale: i64) -> String {
    if scale == 0 {
        return v.to_string();
    }
    let unit = 10i64.pow(scale as u32);
    let a = v.abs();
    let sign = if v < 0 { "-" } else { "" };
    format!("{sign}{}.{:0width$}", a / unit, a % unit, width = scale as usize)
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = ledger::connect();
    let mut scales: HashMap<String, i64> = HashMap::new();
    let mut dates: HashMap<i64, String> = HashMap::new();
    let mut out = String::new();

    for name in input.split_whitespace() {
        let code = match client.@@lg_account_currency(«name») {
            Ok(code) => code,
            Err(Error::Invalid(_)) => {
                writeln!(out, "{name}: invalid").unwrap();
                continue;
            }
            Err(Error::NotFound(_)) => {
                writeln!(out, "{name}: not found").unwrap();
                continue;
            }
            Err(e) => panic!("{e}"),
        };
        let scale = match scales.get(&code) {
            Some(&s) => s,
            None => {
                let s = client.@@lg_currency_scale(«&code»).unwrap();
                scales.insert(code.clone(), s);
                s
            }
        };
        writeln!(out, "{name} {code}").unwrap();
        let (mut after, mut total, mut n) = (0i64, 0i64, 0);
        loop {
            let page = client.@@lg_register(«name, after, 100»).unwrap();
            for &(seq, amount) in &page {
                if !dates.contains_key(&seq) {
                    let d = client.@@lg_entry_date(«seq»).unwrap();
                    dates.insert(seq, format!("{:04}-{:02}-{:02}", d / 10000, d / 100 % 100, d % 100));
                }
                total += amount;
                n += 1;
                writeln!(out, "{seq} {} {} {}", dates[&seq], money(amount, scale), money(total, scale)).unwrap();
            }
            if page.len() < 100 {
                break;
            }
            after = page[page.len() - 1].0;
        }
        writeln!(out, "lines {n} balance {}", money(total, scale)).unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
