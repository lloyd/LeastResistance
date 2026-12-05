mod parcelpost;

use parcelpost::Error;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = parcelpost::connect();
    let mut out = String::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        if !f.is_empty() {
            let result = buy(&mut client, f[0], f[1], &f[2..]);
            writeln!(out, "{} {result}", f[0]).unwrap();
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}

fn buy(client: &mut parcelpost::Client, p: &str, service: &str, carriers: &[&str]) -> String {
    for &carrier in carriers {
        let mut q = match client.@@pp_get_quote(«p, carrier, service») {
            Ok(q) => q,
            Err(Error::Unavailable(_) | Error::NotFound(_) | Error::Invalid(_)) => continue,
            Err(Error::Conflict(_)) => return "not ready".to_string(),
            Err(e) => panic!("{e}"),
        };
        let mut failures = 0;
        while failures < 3 {
            let qq = q.as_str();
            match client.@@pp_buy_label(«qq») {
                Ok(label) => {
                    let label = label.as_str();
                    let tracking = client.@@pp_label_tracking(«label»).unwrap();
                    let price = client.@@pp_label_price(«label»).unwrap();
                    return format!("{tracking} {price}");
                }
                Err(Error::Retryable(_)) => failures += 1,
                Err(Error::Expired(_)) => q = client.@@pp_get_quote(«p, carrier, service»).unwrap(),
                Err(Error::Insufficient(_)) => return "insufficient funds".to_string(),
                Err(e) => panic!("{e}"),
            }
        }
    }
    "failed".to_string()
}
