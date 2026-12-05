mod cronicle;

use cronicle::{Client, Error};
use std::io::{self, Read, Write};

const PAGE: i64 = 20;

fn num(s: &str) -> i64 {
    s.parse().unwrap()
}

/// Maps the errors that end a whole command to the line it prints.
fn failure(e: Error) -> Vec<String> {
    match e {
        Error::Invalid(_) => vec!["invalid".into()],
        Error::NotFound(_) => vec!["missing".into()],
        e => panic!("{e}"),
    }
}

fn series(client: &mut Client, f: &[&str]) -> Result<Vec<String>, Error> {
    let (res, count, length, who, rule) = (f[1], num(f[3]), num(f[5]), f[6], f[7..].join(" "));
    let first = client.@@cr_parse_date(«f[2]»)?;
    let minute = client.@@cr_parse_time(«f[4]»)?;
    let dates = client.@@cr_occurrences(«&rule, first, count»)?;
    let mut out = Vec::new();
    let mut booked = 0;
    for &d in &dates {
        let s = client.@@cr_stamp(«d, minute»)?;
        let note = match client.@@cr_book(«res, s, s + length, who») {
            Ok(id) => {
                booked += 1;
                format!("#{id}")
            }
            Err(Error::Blocked(_)) => "closed".into(),
            Err(Error::Conflict(_)) => "taken".into(),
            Err(e) => return Err(e),
        };
        out.push(format!("{} {note}", client.@@cr_format_date(«d»)?));
    }
    out.push(format!("booked {booked} of {}", dates.len()));
    Ok(out)
}

fn clear(client: &mut Client, f: &[&str]) -> Result<Vec<String>, Error> {
    let (res, who) = (f[1], f[2]);
    let from = client.@@cr_parse_date(«f[3]»)?;
    let to = client.@@cr_parse_date(«f[4]»)?;
    let mut at = client.@@cr_stamp(«from, 0»)?;
    let till = client.@@cr_stamp(«to, 999»)? + 1;
    let mut n = 0;
    loop {
        let rows = client.@@cr_bookings(«res, at, till, PAGE»)?;
        for bk in &rows {
            if bk.who == who {
                client.@@cr_cancel(«bk.id»)?;
                n += 1;
            }
        }
        match rows.last() {
            Some(last) if rows.len() as i64 == PAGE => at = last.start + 1,
            _ => break,
        }
    }
    Ok(vec![format!("cleared {n}")])
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = cronicle::connect();
    let mut out = String::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        let result = if f.len() >= 8 && f[0] == "series" {
            series(&mut client, &f)
        } else if f.len() == 5 && f[0] == "clear" {
            clear(&mut client, &f)
        } else {
            continue;
        };
        for l in result.unwrap_or_else(failure) {
            out.push_str(&l);
            out.push('\n');
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
