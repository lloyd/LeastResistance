mod docweave;

use docweave::{Builder, Error};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn segments(text: &str) -> Vec<(&'static str, String)> {
    let b = text.as_bytes();
    let mut out = Vec::new();
    let mut plain = String::new();
    let mut i = 0;
    while i < b.len() {
        let style = match b[i] {
            b'*' => Some("bold"),
            b'_' => Some("italic"),
            b'`' => Some("code"),
            _ => None,
        };
        let close = style.and_then(|_| b[i + 1..].iter().position(|c| *c == b[i])).map(|k| i + 1 + k);
        match (style, close) {
            (Some(style), Some(j)) if j > i + 1 => {
                if !plain.is_empty() {
                    out.push(("plain", std::mem::take(&mut plain)));
                }
                out.push((style, text[i + 1..j].to_string()));
                i = j + 1;
            }
            _ => {
                plain.push(b[i] as char);
                i += 1;
            }
        }
    }
    if !plain.is_empty() {
        out.push(("plain", plain));
    }
    out
}

enum Line<'a> {
    Heading(usize, &'a str),
    Item(bool, &'a str),
    Row(Vec<&'a str>),
    Attr(&'a str, &'a str),
    Para(&'a str),
}

fn classify(line: &str) -> Line<'_> {
    let level = line.len() - line.trim_start_matches('#').len();
    if level > 0 && line[level..].starts_with(' ') {
        return Line::Heading(level, &line[level + 1..]);
    }
    if let Some(rest) = line.strip_prefix("- ") {
        return Line::Item(false, rest);
    }
    let digits = line.len() - line.trim_start_matches(|c: char| c.is_ascii_digit()).len();
    if digits > 0 && line[digits..].starts_with(". ") {
        return Line::Item(true, &line[digits + 2..]);
    }
    if line.len() >= 4 && line.starts_with("| ") && line.ends_with(" |") {
        return Line::Row(line[2..line.len() - 2].split(" | ").collect());
    }
    if let Some((key, value)) = line.strip_prefix('@').and_then(|r| r.split_once('=')) {
        return Line::Attr(key, value);
    }
    Line::Para(line)
}

#[derive(Clone, Copy, PartialEq)]
enum Holder {
    Para,
    Item,
    Cell,
}

#[derive(Clone, Copy, PartialEq)]
enum Block {
    Bullet,
    Ordered,
    Table,
}

struct Import {
    b: Builder,
    sections: usize,
    block: Option<Block>,
}

impl Import {
    fn inline(&mut self, holder: Holder, text: &str) -> Result<(), Error> {
        let b = &mut self.b;
        let segs = segments(text);
        if let [("plain", t)] = segs.as_slice() {
            let t = t.as_str();
            match holder {
                Holder::Para => b.@@dw_para(«t»)?,
                Holder::Item => b.@@dw_item(«t»)?,
                Holder::Cell => b.@@dw_cell(«t»)?,
            };
            return Ok(());
        }
        match holder {
            Holder::Para => b.@@dw_open_para()?,
            Holder::Item => b.@@dw_open_item()?,
            Holder::Cell => b.@@dw_open_cell()?,
        };
        for (style, t) in &segs {
            let (style, t) = (*style, t.as_str());
            if style == "plain" {
                b.@@dw_plain(«t»)?;
            } else {
                b.@@dw_styled(«t, style»)?;
            }
        }
        match holder {
            Holder::Para => b.@@dw_close_para()?,
            Holder::Item => b.@@dw_close_item()?,
            Holder::Cell => b.@@dw_close_cell()?,
        };
        Ok(())
    }

    fn end_block(&mut self) -> Result<(), Error> {
        match self.block.take() {
            Some(Block::Table) => {
                self.b.@@dw_close_table()?;
            }
            Some(_) => {
                self.b.@@dw_close_list()?;
            }
            None => {}
        }
        Ok(())
    }

    fn open_block(&mut self, block: Block, columns: usize) -> Result<(), Error> {
        if self.block == Some(block) {
            return Ok(());
        }
        self.end_block()?;
        if block == Block::Table {
            self.b.@@dw_open_table(«columns as i64»)?;
        } else {
            self.b.@@dw_open_list(«block == Block::Ordered»)?;
        }
        self.block = Some(block);
        Ok(())
    }

    fn line(&mut self, line: Line) -> Result<(), Error> {
        match line {
            Line::Attr(key, value) => {
                self.b.@@dw_attr(«key, value»)?;
            }
            Line::Item(ordered, text) => {
                self.open_block(if ordered { Block::Ordered } else { Block::Bullet }, 0)?;
                self.inline(Holder::Item, text)?;
            }
            Line::Row(cells) => {
                self.open_block(Block::Table, cells.len())?;
                self.b.@@dw_open_row()?;
                for c in cells {
                    self.inline(Holder::Cell, c)?;
                }
                self.b.@@dw_close_row()?;
            }
            Line::Heading(level, title) => {
                self.end_block()?;
                while self.sections >= level {
                    self.b.@@dw_close_section()?;
                    self.sections -= 1;
                }
                self.b.@@dw_open_section(«title»)?;
                self.sections += 1;
            }
            Line::Para(text) => {
                self.end_block()?;
                self.inline(Holder::Para, text)?;
            }
        }
        Ok(())
    }

    fn finish(&mut self) -> Result<i64, Error> {
        self.end_block()?;
        while self.sections > 0 {
            self.b.@@dw_close_section()?;
            self.sections -= 1;
        }
        self.b.@@dw_commit()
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

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = docweave::connect();
    let mut out = String::new();
    let mut name: Option<&str> = None;
    let mut imp: Option<Import> = None;
    for (i, line) in input.lines().enumerate() {
        let n = i + 1;
        let Some(doc) = name else {
            let doc = line.strip_prefix("doc ").unwrap();
            name = Some(doc);
            imp = match client.@@dw_begin(«doc») {
                Ok(b) => Some(Import { b, sections: 0, block: None }),
                Err(e) => {
                    writeln!(out, "{doc}: {} at line {n}", kind(&e)).unwrap();
                    None
                }
            };
            continue;
        };
        if line == "end" {
            if let Some(mut im) = imp.take() {
                match im.finish() {
                    Ok(made) => writeln!(out, "{doc}: {made} nodes").unwrap(),
                    Err(e) => {
                        writeln!(out, "{doc}: {} at line {n}", kind(&e)).unwrap();
                        im.b.@@dw_abandon().unwrap();
                    }
                }
            }
            name = None;
        } else if let Some(im) = imp.as_mut()
            && let Err(e) = im.line(classify(line))
        {
            writeln!(out, "{doc}: {} at line {n}", kind(&e)).unwrap();
            im.b.@@dw_abandon().unwrap();
            imp = None;
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
