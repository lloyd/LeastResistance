mod parcelpost;

use parcelpost::Error;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = parcelpost::connect();
    let mut out = String::new();

    for t in input.lines().map(str::trim).filter(|l| !l.is_empty()) {
        let p = match client.@@pp_find_tracking(«t») {
            Ok(p) => p,
            Err(Error::Invalid(_)) => {
                writeln!(out, "{t} invalid").unwrap();
                continue;
            }
            Err(Error::NotFound(_)) => {
                writeln!(out, "{t} unknown").unwrap();
                continue;
            }
            Err(e) => panic!("{e}"),
        };
        let p = p.as_str();
        let status = client.@@pp_parcel_status(«p»).unwrap();
        write!(out, "{t} {p} {status}").unwrap();
        if status == "held" {
            write!(out, " {}", client.@@pp_hold_reason(«p»).unwrap()).unwrap();
        }
        out.push('\n');
        let mut n: i64 = 0;
        loop {
            let page = client.@@pp_history(«p, n, 20»).unwrap();
            for (code, place) in &page {
                n += 1;
                writeln!(out, "  {n} {code} {place}").unwrap();
            }
            if page.len() < 20 {
                break;
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
