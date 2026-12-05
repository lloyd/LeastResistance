mod cronicle;

use cronicle::{Booking, Client, Error};
use std::io::{self, Read, Write};

const PAGE: i64 = 20;

fn agenda(client: &mut Client, res: &str, a: &str, b: &str) -> Result<Vec<String>, Error> {
    let (first, last) = match client.@@cr_parse_date(«a»).and_then(|f| Ok((f, client.@@cr_parse_date(«b»)?))) {
        Ok(p) => p,
        Err(Error::Invalid(_)) => return Ok(vec!["bad date".to_string()]),
        Err(e) => return Err(e),
    };
    let since = client.@@cr_stamp(«first, 0»)?;
    let till = client.@@cr_stamp(«last, 999»)? + 1;
    if till < since {
        return Ok(vec!["bad range".to_string()]);
    }
    let mut rows: Vec<Booking> = Vec::new();
    let mut at = since;
    loop {
        let page = match client.@@cr_bookings(«res, at, till, PAGE») {
            Ok(p) => p,
            Err(Error::NotFound(_) | Error::Invalid(_)) => return Ok(vec!["no such resource".to_string()]),
            Err(e) => return Err(e),
        };
        let full = page.len() as i64 == PAGE;
        if let Some(last) = page.last() {
            at = last.start + 1;
        }
        rows.extend(page);
        if !full {
            break;
        }
    }
    let mut out = Vec::new();
    for bk in &rows {
        let day = client.@@cr_stamp_date(«bk.start»)?;
        let base = bk.start - bk.start % 1000;
        let weekday = match client.@@cr_weekday(«day») {
            Ok(w) => format!("w{w}"),
            Err(Error::Outside(_)) => "fold".to_string(),
            Err(e) => return Err(e),
        };
        let start = client.@@cr_format_time(«bk.start - base»)?;
        let stop = client.@@cr_format_time(«bk.stop - base»)?;
        let date = client.@@cr_format_date(«day»)?;
        out.push(format!("{date} {weekday} {start}-{stop} {} #{}", bk.who, bk.id));
    }
    out.push(format!("total {}", rows.len()));
    Ok(out)
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = cronicle::connect();
    let mut out = String::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        if let [res, a, b] = f.as_slice() {
            for s in agenda(&mut client, res, a, b).unwrap() {
                out.push_str(&s);
                out.push('\n');
            }
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
