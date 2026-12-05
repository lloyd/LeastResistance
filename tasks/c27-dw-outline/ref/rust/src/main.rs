mod docweave;

use docweave::Error;
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const PAGE: i64 = 50;

fn names(client: &mut docweave::Client, lines: &[&str]) -> Vec<String> {
    let mut out = Vec::new();
    for line in lines {
        if *line != "*" {
            out.push(line.to_string());
            continue;
        }
        let mut after = String::new();
        loop {
            let page = client.@@dw_docs(«&after, PAGE»).unwrap();
            let full = page.len() as i64 == PAGE;
            out.extend(page);
            if !full {
                break;
            }
            after = out.last().unwrap().clone();
        }
    }
    out
}

fn walk(client: &mut docweave::Client, name: &str) -> Result<Vec<(i64, i64, String)>, Error> {
    let mut steps = Vec::new();
    let mut after = 0;
    loop {
        let page = client.@@dw_walk(«name, after, PAGE»)?;
        let full = page.len() as i64 == PAGE;
        steps.extend(page);
        if !full {
            return Ok(steps);
        }
        after = steps.last().unwrap().0;
    }
}

fn outline(client: &mut docweave::Client, name: &str, out: &mut String) {
    let steps = match walk(client, name) {
        Ok(s) => s,
        Err(Error::Invalid(_)) => return writeln!(out, "{name}: invalid").unwrap(),
        Err(Error::NotFound(_)) => return writeln!(out, "{name}: not_found").unwrap(),
        Err(e) => panic!("{e}"),
    };
    writeln!(out, "{name}: {} nodes", steps.len()).unwrap();
    let mut numbers: Vec<u32> = Vec::new();
    let mut last: HashMap<i64, (i64, &str)> = HashMap::new();
    let mut rows = Vec::new();
    let mut paras: HashMap<i64, u32> = HashMap::new();
    for (node, depth, kind) in &steps {
        last.insert(*depth, (*node, kind.as_str()));
        if kind == "section" {
            numbers.truncate(*depth as usize);
            if numbers.len() == *depth as usize {
                *numbers.last_mut().unwrap() += 1;
            } else {
                numbers.push(1);
            }
            let number: Vec<String> = numbers.iter().map(|n| n.to_string()).collect();
            let title = client.@@dw_text_of(«name, *node»).unwrap();
            rows.push((*node, number.join("."), title));
        } else if kind == "para" {
            let (parent, parent_kind) = last[&(depth - 1)];
            if parent_kind == "section" {
                *paras.entry(parent).or_default() += 1;
            }
        }
    }
    for (node, number, title) in rows {
        writeln!(out, "{number} {title} ({})", paras.get(&node).copied().unwrap_or(0)).unwrap();
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let lines: Vec<&str> = input.lines().filter(|l| !l.is_empty()).collect();
    let mut client = docweave::connect();
    let mut out = String::new();
    for name in names(&mut client, &lines) {
        outline(&mut client, &name, &mut out);
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
