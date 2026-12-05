mod parcelpost;

use parcelpost::Error;
use std::collections::HashSet;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let lines: Vec<Vec<&str>> = input.lines().map(|l| l.split_whitespace().collect::<Vec<_>>()).filter(|f| !f.is_empty()).collect();
    let mut client = parcelpost::connect();
    let mut out = String::new();
    let (mut i, mut n) = (0, 0);
    while i < lines.len() {
        let head = &lines[i];
        i += 1;
        let start = i;
        while lines[i][0] != "end" {
            i += 1;
        }
        n += 1;
        let day: i64 = head[3].parse().unwrap();
        shipment(&mut client, &mut out, n, head[1], head[2], day, &lines[start..i]);
        i += 1;
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}

/// Calls f again after up to two retryable failures; returns the last call's result.
fn retry<T>(mut f: impl FnMut() -> Result<T, Error>) -> Result<T, Error> {
    let mut r = f();
    for _ in 1..3 {
        if !matches!(r, Err(Error::Retryable(_))) {
            break;
        }
        r = f();
    }
    r
}

fn buy(client: &mut parcelpost::Client, p: &str, carrier: &str, service: &str) -> Result<String, Error> {
    let mut q = client.@@pp_get_quote(«p, carrier, service»)?;
    let mut failures = 0;
    loop {
        let qq = q.as_str();
        match client.@@pp_buy_label(«qq») {
            Err(Error::Retryable(m)) => {
                failures += 1;
                if failures == 3 {
                    return Err(Error::Retryable(m));
                }
            }
            Err(Error::Expired(_)) => q = client.@@pp_get_quote(«p, carrier, service»)?,
            other => return other,
        }
    }
}

fn label_all(
    client: &mut parcelpost::Client, account: &str, origin: &str, items: &[Vec<&str>], parcels: &mut Vec<String>,
    labels: &mut Vec<String>,
) -> Result<(), (usize, Error)> {
    for (k, it) in items.iter().enumerate() {
        let n: Vec<i64> = it[1..5].iter().map(|x| x.parse().unwrap()).collect();
        let (weight, length, width, height) = (n[0], n[1], n[2], n[3]);
        let p = client.@@pp_create_parcel(«account, weight, length, width, height»).map_err(|e| (k + 1, e))?;
        parcels.push(p.clone());
        let p = p.as_str();
        let to = it[0];
        client.@@pp_set_route(«p, origin, to»).map_err(|e| (k + 1, e))?;
        labels.push(buy(client, p, it[5], it[6]).map_err(|e| (k + 1, e))?);
    }
    Ok(())
}

fn shipment(client: &mut parcelpost::Client, out: &mut String, n: usize, account: &str, origin: &str, day: i64, items: &[Vec<&str>]) {
    let (mut parcels, mut labels) = (Vec::new(), Vec::new());
    if let Err((k, e)) = label_all(client, account, origin, items, &mut parcels, &mut labels) {
        writeln!(out, "shipment {n} failed at parcel {k}: {}", e.kind()).unwrap();
        let mut stuck = HashSet::new();
        for (p, label) in parcels.iter().zip(&labels) {
            let l = label.as_str();
            match retry(|| client.@@pp_void_label(«l»)) {
                Ok(_) => {}
                Err(Error::Retryable(_)) => {
                    writeln!(out, "  stuck {label}").unwrap();
                    stuck.insert(p.clone());
                }
                Err(e) => panic!("{e}"),
            }
        }
        for p in &parcels {
            if !stuck.contains(p) {
                let p = p.as_str();
                client.@@pp_cancel_parcel(«p»).unwrap();
            }
        }
        return;
    }
    match client.@@pp_create_pickup(«account, origin, day») {
        Err(e) => writeln!(out, "shipment {n} not picked up: {}", e.kind()).unwrap(),
        Ok(pickup) => {
            let k = pickup.as_str();
            for p in &parcels {
                let p = p.as_str();
                client.@@pp_pickup_add(«k, p»).unwrap();
            }
            match retry(|| client.@@pp_complete_pickup(«k»)) {
                Ok(accepted) => writeln!(out, "shipment {n} picked up {pickup} {accepted}").unwrap(),
                Err(Error::Retryable(_)) => {
                    client.@@pp_cancel_pickup(«k»).unwrap();
                    writeln!(out, "shipment {n} not picked up: retryable").unwrap();
                }
                Err(e) => panic!("{e}"),
            }
        }
    }
    for (p, label) in parcels.iter().zip(&labels) {
        let l = label.as_str();
        let tracking = client.@@pp_label_tracking(«l»).unwrap();
        let price = client.@@pp_label_price(«l»).unwrap();
        writeln!(out, "  {p} {tracking} {price}").unwrap();
    }
}
