mod parcelpost;

use parcelpost::Error;
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let lines: Vec<Vec<&str>> = input.lines().map(|l| l.split_whitespace().collect::<Vec<_>>()).filter(|f| !f.is_empty()).collect();
    let account = lines[0][1];
    let mut client = parcelpost::connect();
    let mut out = String::new();

    match client.@@pp_account_status(«account») {
        Ok(status) if status == "closed" => {
            writeln!(out, "{account} closed").unwrap();
            io::stdout().write_all(out.as_bytes()).unwrap();
            return;
        }
        Ok(_) => {}
        Err(Error::NotFound(_)) => {
            client.@@pp_open_account(«account»).unwrap();
            writeln!(out, "opened {account}").unwrap();
        }
        Err(e) => panic!("{e}"),
    }
    let mut keys: HashMap<String, String> = HashMap::new();
    let mut orders = 0;
    for f in &lines[1..] {
        match f[0] {
            "deposit" => match client.@@pp_deposit(«account, f[1].parse().unwrap()») {
                Ok(balance) => writeln!(out, "balance {balance}").unwrap(),
                Err(Error::Invalid(_)) => out.push_str("invalid amount\n"),
                Err(e) => panic!("{e}"),
            },
            "address" => {
                keys.remove(f[1]);
                match client.@@pp_add_address(«account, f[2], f[3], f[4]») {
                    Ok(a) => {
                        writeln!(out, "{} {a}", f[1]).unwrap();
                        keys.insert(f[1].to_string(), a);
                    }
                    Err(Error::BadAddress(_)) => writeln!(out, "{} bad address", f[1]).unwrap(),
                    Err(e) => panic!("{e}"),
                }
            }
            "order" => {
                orders += 1;
                let result = order(&mut client, account, &keys, &f[1..]);
                writeln!(out, "order {orders}: {result}").unwrap();
            }
            _ => {}
        }
    }
    writeln!(out, "balance {}", client.@@pp_balance(«account»).unwrap()).unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}

fn order(client: &mut parcelpost::Client, account: &str, keys: &HashMap<String, String>, f: &[&str]) -> String {
    let (Some(from), Some(to)) = (keys.get(f[0]), keys.get(f[1])) else {
        return "unknown address".to_string();
    };
    let (from, to) = (from.as_str(), to.as_str());
    let n: Vec<i64> = f[2..6].iter().map(|x| x.parse().unwrap()).collect();
    let (weight, length, width, height) = (n[0], n[1], n[2], n[3]);
    let (carrier, service) = (f[6], f[7]);
    let p = match client.@@pp_create_parcel(«account, weight, length, width, height») {
        Ok(p) => p,
        Err(Error::Invalid(_)) => return "invalid parcel".to_string(),
        Err(e) => panic!("{e}"),
    };
    let p = p.as_str();
    let bought = client
        .@@pp_set_route(«p, from, to»)
        .and_then(|()| client.@@pp_get_quote(«p, carrier, service»))
        .and_then(|q| client.@@pp_buy_label(«q.as_str()»));
    match bought {
        Ok(label) => {
            let label = label.as_str();
            let tracking = client.@@pp_label_tracking(«label»).unwrap();
            let price = client.@@pp_label_price(«label»).unwrap();
            format!("{p} {tracking} {price}")
        }
        Err(e) => {
            client.@@pp_cancel_parcel(«p»).unwrap();
            match e {
                Error::BadAddress(_) => "bad route",
                Error::Unavailable(_) => "carrier down",
                Error::Insufficient(_) => "insufficient funds",
                _ => "no service",
            }
            .to_string()
        }
    }
}
