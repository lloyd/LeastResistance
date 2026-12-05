mod docweave;

use docweave::{Client, Error};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

enum Failure {
    NoMatch,
    Lib(Error),
}

impl From<Error> for Failure {
    fn from(e: Error) -> Self {
        Failure::Lib(e)
    }
}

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

struct Step<'a> {
    line: &'a str,
    block: Vec<&'a str>,
}

fn select(c: &mut Client, doc: &str, sel: &str) -> Result<i64, Failure> {
    if sel == "root" {
        return Ok(c.@@dw_root(«doc»)?);
    }
    let (key, value) = sel.split_once('=').unwrap_or((sel, ""));
    let found = c.@@dw_find(«doc, key, value»)?;
    found.first().copied().ok_or(Failure::NoMatch)
}

fn add_rows(c: &mut Client, doc: &str, node: i64, lines: &[&str]) -> Result<(), Error> {
    let mut b = c.@@dw_graft(«doc, node, -1»)?;
    let mut fill = || -> Result<(), Error> {
        for line in lines {
            b.@@dw_open_row()?;
            for cell in line.split(" | ") {
                b.@@dw_cell(«cell»)?;
            }
            b.@@dw_close_row()?;
        }
        let mut attempt = 1;
        loop {
            match b.@@dw_commit() {
                Err(Error::Busy(_)) if attempt < 3 => attempt += 1,
                other => return other.map(|_| ()),
            }
        }
    };
    let res = fill();
    if res.is_err() {
        b.@@dw_abandon().unwrap();
    }
    res
}

fn run(c: &mut Client, doc: &str, s: &Step) -> Result<(), Failure> {
    let f: Vec<&str> = s.line.splitn(3, ' ').collect();
    let node = select(c, doc, f[1])?;
    let rest = f.get(2).copied().unwrap_or("");
    match f[0] {
        "add" => {
            c.@@dw_insert_para(«doc, node, -1, rest»)?;
        }
        "rows" => add_rows(c, doc, node, &s.block)?,
        "title" => c.@@dw_set_text(«doc, node, rest»)?,
        "drop" => {
            c.@@dw_delete(«doc, node»)?;
        }
        _ => {
            let (key, value) = rest.split_once('=').unwrap_or((rest, ""));
            c.@@dw_set_attr(«doc, node, key, value»)?;
        }
    }
    Ok(())
}

// Edits go to a copy, so a failed job only has to throw the copy away and the
// original keeps its id counter untouched.
fn job(c: &mut Client, doc: &str, steps: &[Step]) -> String {
    let wip = format!("{doc}_wip");
    if let Err(e) = c.@@dw_copy(«doc, &wip») {
        return format!("{doc}: {}", kind(&e));
    }
    for (k, s) in steps.iter().enumerate() {
        if let Err(f) = run(c, &wip, s) {
            c.@@dw_drop(«&wip»).unwrap();
            let why = match &f {
                Failure::NoMatch => "no match",
                Failure::Lib(e) => kind(e),
            };
            return format!("{doc}: failed at step {} ({why})", k + 1);
        }
    }
    let size = c.@@dw_size(«&wip»).unwrap();
    c.@@dw_drop(«doc»).unwrap();
    c.@@dw_rename(«&wip, doc»).unwrap();
    format!("{doc}: ok, {size} nodes")
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let lines: Vec<&str> = input.lines().collect();
    let mut c = docweave::connect();
    let mut out = String::new();
    let mut i = 0;
    while i < lines.len() {
        let doc = lines[i].strip_prefix("job ").unwrap();
        i += 1;
        let mut steps = Vec::new();
        while lines[i] != "done" {
            let mut s = Step { line: lines[i], block: Vec::new() };
            i += 1;
            if s.line.starts_with("rows ") {
                while lines[i] != "end" {
                    s.block.push(lines[i]);
                    i += 1;
                }
                i += 1;
            }
            steps.push(s);
        }
        i += 1;
        writeln!(out, "{}", job(&mut c, doc, &steps)).unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
