mod docweave;

use docweave::{Builder, Client, Error};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn kind(e: &Error) -> &'static str {
    match e {
        Error::Invalid(_) => "invalid",
        Error::NotFound(_) => "not_found",
        Error::Conflict(_) => "conflict",
        Error::Nesting(_) => "nesting",
        Error::Broken(_) => "broken",
        Error::Busy(_) => "busy",
    }
}

fn steps(b: &mut Builder, body: &[&str]) -> Result<(), Error> {
    let (mut section, mut listing) = (false, false);
    for &line in body {
        if let Some(text) = line.strip_prefix("- ") {
            if !listing {
                b.@@dw_open_list(«false»)?;
                listing = true;
            }
            b.@@dw_item(«text»)?;
            continue;
        }
        if let Some((key, value)) = line.strip_prefix('@').and_then(|r| r.split_once('=')) {
            b.@@dw_attr(«key, value»)?;
            continue;
        }
        if listing {
            b.@@dw_close_list()?;
            listing = false;
        }
        if let Some(title) = line.strip_prefix("# ") {
            if section {
                b.@@dw_close_section()?;
            }
            b.@@dw_open_section(«title»)?;
            section = true;
        } else {
            b.@@dw_para(«line»)?;
        }
    }
    if listing {
        b.@@dw_close_list()?;
    }
    if section {
        b.@@dw_close_section()?;
    }
    Ok(())
}

fn make(c: &mut Client, name: &str, body: &[&str]) -> String {
    let mut last = "";
    for attempt in 1..=3 {
        match c.@@dw_build(«name, |b: &mut Builder| steps(b, body)») {
            Ok(made) => return format!("{name}: {made} nodes, attempt {attempt}"),
            Err(e @ (Error::Broken(_) | Error::Busy(_))) => last = kind(&e),
            Err(e) => return format!("{name}: {}", kind(&e)),
        }
    }
    format!("{name}: gave up ({last})")
}

fn redo(c: &mut Client, name: &str) -> Result<(), Error> {
    if c.@@dw_exists(«name»)? {
        c.@@dw_drop(«name»)?;
    }
    Ok(())
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut c = docweave::connect();
    let mut out = String::new();
    let mut head: Option<(&str, &str)> = None;
    let mut body = Vec::new();
    for line in input.lines() {
        let Some((op, name)) = head else {
            head = line.split_once(' ');
            body.clear();
            continue;
        };
        if line != "end" {
            body.push(line);
            continue;
        }
        head = None;
        if op == "redo"
            && let Err(e) = redo(&mut c, name)
        {
            writeln!(out, "{name}: {}", kind(&e)).unwrap();
            continue;
        }
        writeln!(out, "{}", make(&mut c, name, &body)).unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
