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
        if f.len() < 2 {
            continue;
        }
        if f[0] == "statement" {
            statement(&mut client, f[1], &mut out);
            continue;
        }
        let t = f[1];
        let result = match client.@@pp_find_tracking(«t») {
            Ok(p) if f[0] == "refund" => refund(&mut client, &p),
            Ok(p) => ship_return(&mut client, &p),
            Err(Error::Invalid(_)) => "invalid".to_string(),
            Err(Error::NotFound(_)) => "unknown".to_string(),
            Err(e) => panic!("{e}"),
        };
        writeln!(out, "{} {t} {result}", f[0]).unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}

fn refund(client: &mut parcelpost::Client, p: &str) -> String {
    let label = client.@@pp_parcel_label(«p»).unwrap();
    let label = label.as_str();
    match client.@@pp_void_label(«label») {
        Ok(amount) => amount.to_string(),
        Err(Error::Conflict(_)) => "in use".to_string(),
        Err(e) => panic!("{e}"),
    }
}

fn ship_return(client: &mut parcelpost::Client, p: &str) -> String {
    let r = match client.@@pp_create_return(«p») {
        Ok(r) => r,
        Err(Error::Conflict(_)) => return "not returnable".to_string(),
        Err(e) => panic!("{e}"),
    };
    let r = r.as_str();
    let label = client.@@pp_parcel_label(«p»).unwrap();
    let label = label.as_str();
    let (carrier, service) = client.@@pp_label_carrier(«label»).unwrap();
    let (carrier, service) = (carrier.as_str(), service.as_str());
    let bought = client.@@pp_get_quote(«r, carrier, service»).and_then(|q| client.@@pp_buy_label(«q.as_str()»));
    let why = match bought {
        Ok(label) => {
            let label = label.as_str();
            let tracking = client.@@pp_label_tracking(«label»).unwrap();
            let price = client.@@pp_label_price(«label»).unwrap();
            return format!("{r} {tracking} {price}");
        }
        Err(Error::Unavailable(_)) => "carrier down",
        Err(Error::NotFound(_)) => "no service",
        Err(Error::Insufficient(_)) => "insufficient funds",
        Err(e) => panic!("{e}"),
    };
    client.@@pp_cancel_parcel(«r»).unwrap();
    format!("failed {why}")
}

fn statement(client: &mut parcelpost::Client, account: &str, out: &mut String) {
    let n = match client.@@pp_ledger_size(«account») {
        Ok(n) => n,
        Err(Error::Invalid(_)) => return writeln!(out, "statement {account} invalid").unwrap(),
        Err(Error::NotFound(_)) => return writeln!(out, "statement {account} unknown").unwrap(),
        Err(e) => panic!("{e}"),
    };
    let entries = if n > 0 { client.@@pp_ledger(«account, (n - 5).max(0), 5»).unwrap() } else { Vec::new() };
    writeln!(out, "statement {account} {}", client.@@pp_balance(«account»).unwrap()).unwrap();
    for (amount, memo) in entries {
        writeln!(out, "  {amount} {memo}").unwrap();
    }
}
