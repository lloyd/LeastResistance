mod parcelpost;

use parcelpost::Error;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = parcelpost::connect();
    let mut out = String::new();

    let mut offers: Vec<(String, String)> = Vec::new();
    for carrier in client.@@pp_list_carriers().unwrap() {
        let c = carrier.as_str();
        if client.@@pp_carrier_up(«c»).unwrap() {
            for service in client.@@pp_list_services(«c»).unwrap() {
                offers.push((carrier.clone(), service));
            }
        }
    }

    for p in input.lines().map(str::trim).filter(|l| !l.is_empty()) {
        let status = match client.@@pp_parcel_status(«p») {
            Ok(s) => s,
            Err(Error::Invalid(_)) => {
                writeln!(out, "{p} invalid").unwrap();
                continue;
            }
            Err(Error::NotFound(_)) => {
                writeln!(out, "{p} unknown").unwrap();
                continue;
            }
            Err(e) => panic!("{e}"),
        };
        if status != "created" {
            writeln!(out, "{p} {status}").unwrap();
            continue;
        }
        match quote_all(&mut client, p, &offers) {
            None => writeln!(out, "{p} no route").unwrap(),
            Some(mut quotes) => {
                quotes.sort();
                writeln!(out, "{p} {} quotes", quotes.len()).unwrap();
                for (price, carrier, service) in quotes {
                    writeln!(out, "  {carrier} {service} {price}").unwrap();
                }
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}

/// Every offer's quote for the parcel, or None when it has no route.
fn quote_all(client: &mut parcelpost::Client, p: &str, offers: &[(String, String)]) -> Option<Vec<(i64, String, String)>> {
    let mut quotes = Vec::new();
    for (carrier, service) in offers {
        let (c, s) = (carrier.as_str(), service.as_str());
        match client.@@pp_get_quote(«p, c, s») {
            Ok(q) => {
                let q = q.as_str();
                quotes.push((client.@@pp_quote_price(«q»).unwrap(), carrier.clone(), service.clone()));
            }
            Err(Error::NotFound(_)) => {}
            Err(Error::Conflict(_)) => return None,
            Err(e) => panic!("{e}"),
        }
    }
    Some(quotes)
}
