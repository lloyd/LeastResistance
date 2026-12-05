mod cronicle;

use cronicle::{Client, Error};
use std::io::{self, Read, Write};

fn answer(client: &mut Client, res: &str, text: &str, length: i64) -> Result<String, Error> {
    let date = match client.@@cr_parse_date(«text») {
        Ok(d) => d,
        Err(Error::Invalid(_)) => return Ok("bad date".into()),
        Err(e) => return Err(e),
    };
    let windows = match client.@@cr_free_windows(«res, date») {
        Ok(w) => w,
        Err(Error::NotFound(_) | Error::Invalid(_)) => return Ok("no such resource".into()),
        Err(Error::Blocked(_)) => {
            return match client.@@cr_holiday(«date») {
                Ok(name) => Ok(format!("closed: {name}")),
                Err(Error::NotFound(_)) => Ok("closed: rest".into()),
                Err(e) => Err(e),
            };
        }
        Err(e) => return Err(e),
    };
    let mut spans = Vec::new();
    for (a, b) in windows {
        if b - a >= length {
            let base = a - a % 1000;
            let start = client.@@cr_format_time(«a - base»)?;
            let stop = client.@@cr_format_time(«b - base»)?;
            spans.push(format!("{start}-{stop}"));
        }
    }
    if !spans.is_empty() {
        return Ok(format!("free: {}", spans.join(" ")));
    }
    let next = client.@@cr_add_days(«date, 1»)?;
    let start = client.@@cr_stamp(«next, 0»)?;
    match client.@@cr_first_fit(«res, start, length») {
        Ok(found) => Ok(format!("full; next: {}", client.@@cr_format_stamp(«found»)?)),
        Err(Error::NotFound(_)) => Ok("full; next: none".into()),
        Err(e) => Err(e),
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = cronicle::connect();
    let mut out = String::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        if let [res, text, length] = f.as_slice() {
            out.push_str(&answer(&mut client, res, text, length.parse().unwrap()).unwrap());
            out.push('\n');
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
