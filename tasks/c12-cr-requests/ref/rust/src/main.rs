mod cronicle;

use cronicle::{Client, Error};
use std::io::{self, Read, Write};

fn num(s: &str) -> i64 {
    s.parse().unwrap()
}

fn start_of(client: &mut Client, date: &str, time: &str) -> Result<i64, Error> {
    let d = client.@@cr_parse_date(«date»)?;
    let t = client.@@cr_parse_time(«time»)?;
    client.@@cr_stamp(«d, t»)
}

fn book_or_bump(client: &mut Client, f: &[&str]) -> Result<String, Error> {
    let (res, length, who) = (f[1], num(f[4]), f[5]);
    let s = start_of(client, f[2], f[3])?;
    match client.@@cr_book(«res, s, s + length, who») {
        Ok(id) => return Ok(format!("#{id}")),
        Err(Error::Conflict(_)) if f[0] == "bump" => {}
        Err(e) => return Err(e),
    }
    let found = match client.@@cr_first_fit(«res, s, length») {
        Ok(found) => found,
        Err(Error::NotFound(_)) => return Ok("taken".into()),
        Err(e) => return Err(e),
    };
    if found / 1000 != s / 1000 {
        return Ok("taken".into());
    }
    let id = client.@@cr_book(«res, found, found + length, who»)?;
    Ok(format!("#{id} at {}", client.@@cr_format_time(«found % 1000»)?))
}

fn request(client: &mut Client, f: &[&str]) -> Result<Option<String>, Error> {
    let text = match f[0] {
        "book" | "bump" => book_or_bump(client, f)?,
        "cancel" => {
            client.@@cr_cancel(«num(f[1])»)?;
            format!("cancelled #{}", f[1])
        }
        "move" => {
            let s = start_of(client, f[2], f[3])?;
            client.@@cr_move(«num(f[1]), s»)?;
            format!("moved #{}", f[1])
        }
        "shift" => {
            let bk = client.@@cr_booking(«num(f[1])»)?;
            let d = client.@@cr_stamp_date(«bk.start»)?;
            let day = client.@@cr_add_days(«d, num(f[2])»)?;
            let s = client.@@cr_stamp(«day, bk.start % 1000»)?;
            client.@@cr_move(«bk.id, s»)?;
            format!("moved #{} to {}", bk.id, client.@@cr_format_date(«day»)?)
        }
        "show" => {
            let bk = client.@@cr_booking(«num(f[1])»)?;
            let base = bk.start - bk.start % 1000;
            let d = client.@@cr_stamp_date(«bk.start»)?;
            let date = client.@@cr_format_date(«d»)?;
            let start = client.@@cr_format_time(«bk.start - base»)?;
            let stop = client.@@cr_format_time(«bk.stop - base»)?;
            format!("#{} {} {date} {start}-{stop} {}", bk.id, bk.resource, bk.who)
        }
        _ => return Ok(None),
    };
    Ok(Some(text))
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = cronicle::connect();
    let mut out = String::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        if f.is_empty() {
            continue;
        }
        let text = match request(&mut client, &f) {
            Ok(Some(t)) => t,
            Ok(None) => continue,
            Err(Error::Invalid(_)) => "invalid".into(),
            Err(Error::NotFound(_)) => "missing".into(),
            Err(Error::Blocked(_)) => "blocked".into(),
            Err(Error::Conflict(_)) => "taken".into(),
            Err(e) => panic!("{e}"),
        };
        out.push_str(&text);
        out.push('\n');
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
