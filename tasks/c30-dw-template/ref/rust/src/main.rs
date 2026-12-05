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

fn build(b: &mut Builder, lines: &[&str], rows: bool) -> Result<(i64, i64), Error> {
    for &line in lines {
        if rows {
            b.@@dw_open_row()?;
            for cell in line.split(" | ") {
                b.@@dw_cell(«cell»)?;
            }
            b.@@dw_close_row()?;
        } else {
            b.@@dw_item(«line»)?;
        }
    }
    let last = b.@@dw_last_id()?;
    let made = b.@@dw_commit()?;
    Ok((made, last))
}

fn add(c: &mut Client, doc: &str, slot: &str, lines: &[&str], rows: bool) -> Result<String, Error> {
    let found = c.@@dw_find(«doc, "slot", slot»)?;
    let Some(&parent) = found.first() else {
        return Ok(format!("{slot}: no match"));
    };
    let mut b = c.@@dw_graft(«doc, parent, -1»)?;
    match build(&mut b, lines, rows) {
        Ok((made, last)) => Ok(format!("{slot}: added {made}, last {last}")),
        Err(e) => {
            b.@@dw_abandon().unwrap();
            Err(e)
        }
    }
}

fn fill(c: &mut Client, doc: &str, slot: &str, text: &str) -> Result<String, Error> {
    let found = c.@@dw_find(«doc, "slot", slot»)?;
    if found.is_empty() {
        return Ok(format!("{slot}: no match"));
    }
    for &node in &found {
        c.@@dw_set_text(«doc, node, text»)?;
    }
    Ok(format!("{slot}: filled {}", found.len()))
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let lines: Vec<&str> = input.lines().collect();
    let mut c = docweave::connect();
    let mut out = String::new();
    let (mut doc, mut live, mut i) = ("", false, 0);
    while i < lines.len() {
        let line = lines[i];
        let f: Vec<&str> = line.split(' ').collect();
        i += 1;
        let mut block = Vec::new();
        if f[0] == "rows" || f[0] == "items" {
            while lines[i] != "end" {
                block.push(lines[i]);
                i += 1;
            }
            i += 1;
        }
        if f[0] == "use" {
            doc = f[3];
            live = true;
            if let Err(e) = c.@@dw_copy(«f[1], doc») {
                writeln!(out, "{doc}: {}", kind(&e)).unwrap();
                live = false;
            }
            continue;
        }
        if !live {
            continue;
        }
        if f[0] == "done" {
            let size = c.@@dw_size(«doc»).unwrap();
            let root = c.@@dw_root(«doc»).unwrap();
            let text = c.@@dw_render(«doc, root»).unwrap();
            write!(out, "{doc}: {size} nodes\n{text}").unwrap();
            live = false;
            continue;
        }
        let slot = f[1];
        let res = if f[0] == "fill" {
            fill(&mut c, doc, slot, &f[2..].join(" "))
        } else {
            add(&mut c, doc, slot, &block, f[0] == "rows")
        };
        match res {
            Ok(s) => writeln!(out, "{s}").unwrap(),
            Err(e) => writeln!(out, "{slot}: {}", kind(&e)).unwrap(),
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
