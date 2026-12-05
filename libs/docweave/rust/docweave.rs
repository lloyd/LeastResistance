//! docweave: named documents built as trees of nodes. See docweave.md.
#![allow(dead_code)]

use std::cell::RefCell;
use std::collections::{BTreeMap, BTreeSet, HashMap};
use std::fmt;
use std::rc::Rc;

const FIXTURE: &str = "docweave_fixture.txt";
const STATE: &str = "docweave_state.txt";
const MAX_ATTRS: usize = 8;
const STYLES: [&str; 4] = ["plain", "bold", "italic", "code"];

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Error {
    Invalid(String),
    NotFound(String),
    Conflict(String),
    Nesting(String),
    Broken(String),
    Busy(String),
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Error::Invalid(m) => write!(f, "invalid: {m}"),
            Error::NotFound(m) => write!(f, "not_found: {m}"),
            Error::Conflict(m) => write!(f, "conflict: {m}"),
            Error::Nesting(m) => write!(f, "nesting: {m}"),
            Error::Broken(m) => write!(f, "broken: {m}"),
            Error::Busy(m) => write!(f, "busy: {m}"),
        }
    }
}

impl std::error::Error for Error {}

/// What @@dw_build runs: a closure that fills the builder it is given.
pub trait Plan: FnOnce(&mut Builder) -> Result<(), Error> {}

impl<F: FnOnce(&mut Builder) -> Result<(), Error>> Plan for F {}

#[derive(Clone)]
struct Node {
    id: i64,
    parent: i64,
    kind: String,
    text: String,
    style: String,
    ordered: bool,
    columns: i64,
    attrs: BTreeMap<String, String>,
    kids: Vec<i64>,
}

impl Node {
    fn new(id: i64, parent: i64, kind: &str) -> Node {
        Node {
            id,
            parent,
            kind: kind.to_string(),
            text: String::new(),
            style: "plain".to_string(),
            ordered: false,
            columns: 0,
            attrs: BTreeMap::new(),
            kids: Vec::new(),
        }
    }
}

#[derive(Clone)]
struct Doc {
    nodes: HashMap<i64, Node>,
    root: i64,
    next: i64,
}

fn holds(parent: &str, kind: &str) -> bool {
    match parent {
        "root" | "section" => matches!(kind, "section" | "para" | "list" | "table"),
        "list" => kind == "item",
        "table" => kind == "row",
        "row" => kind == "cell",
        "para" | "item" | "cell" => kind == "span",
        _ => false,
    }
}

impl Doc {
    fn new(next: i64) -> Doc {
        Doc { nodes: HashMap::new(), root: 0, next }
    }

    fn node(&self, id: i64) -> &Node {
        &self.nodes[&id]
    }

    fn add(&mut self, parent: i64, kind: &str, at: i64) -> &mut Node {
        let id = self.next;
        self.next += 1;
        self.nodes.insert(id, Node::new(id, parent, kind));
        if parent == 0 {
            self.root = id;
        } else {
            let kids = &mut self.nodes.get_mut(&parent).unwrap().kids;
            if at < 0 {
                kids.push(id);
            } else {
                kids.insert(at as usize, id);
            }
        }
        self.nodes.get_mut(&id).unwrap()
    }

    /// (id, depth) pairs of a subtree in document order.
    fn order(&self, start: i64) -> Vec<(i64, i64)> {
        let mut out = Vec::new();
        let mut stack = vec![(start, 0)];
        while let Some((id, depth)) = stack.pop() {
            out.push((id, depth));
            for k in self.node(id).kids.iter().rev() {
                stack.push((*k, depth + 1));
            }
        }
        out
    }

    fn columns_of_row(&self, row: i64) -> i64 {
        self.node(self.node(row).parent).columns
    }

    fn inline(&self, id: i64) -> String {
        let n = self.node(id);
        if n.kind == "span" {
            let w = match n.style.as_str() {
                "bold" => "*",
                "italic" => "_",
                "code" => "`",
                _ => "",
            };
            return format!("{w}{}{w}", n.text);
        }
        n.kids.iter().map(|k| self.inline(*k)).collect()
    }

    fn lines(&self, id: i64) -> Vec<String> {
        let n = self.node(id);
        match n.kind.as_str() {
            "list" | "table" => n.kids.iter().map(|k| self.lines(*k).remove(0)).collect(),
            "item" => {
                let list = self.node(n.parent);
                let mark = if list.ordered {
                    format!("{}. ", list.kids.iter().position(|k| *k == id).unwrap() + 1)
                } else {
                    "- ".to_string()
                };
                vec![mark + &self.inline(id)]
            }
            _ => {
                let cells: String = n.kids.iter().map(|k| format!(" {} |", self.inline(*k))).collect();
                vec![format!("|{cells}")]
            }
        }
    }

    /// The blocks of a node, each a list of lines; depth counts the sections above it.
    fn blocks(&self, id: i64, depth: usize, out: &mut Vec<Vec<String>>) {
        let n = self.node(id);
        match n.kind.as_str() {
            "section" => {
                out.push(vec![format!("{} {}", "#".repeat(depth + 1), n.text)]);
                for k in &n.kids {
                    self.blocks(*k, depth + 1, out);
                }
            }
            "root" => {
                for k in &n.kids {
                    self.blocks(*k, depth, out);
                }
            }
            _ if n.kids.is_empty() => {}
            "para" => out.push(vec![self.inline(id)]),
            _ => out.push(self.lines(id)),
        }
    }

    fn render(&self, id: i64) -> String {
        let n = self.node(id);
        let lines = match n.kind.as_str() {
            "root" | "section" | "para" | "list" | "table" => {
                let mut depth = 0;
                let mut p = n.parent;
                while p != 0 {
                    if self.node(p).kind == "section" {
                        depth += 1;
                    }
                    p = self.node(p).parent;
                }
                let mut blocks = Vec::new();
                self.blocks(id, depth, &mut blocks);
                let mut out: Vec<String> = Vec::new();
                for b in blocks {
                    if !out.is_empty() {
                        out.push(String::new());
                    }
                    out.extend(b);
                }
                out
            }
            "item" | "row" => self.lines(id),
            _ => vec![self.inline(id)],
        };
        lines.into_iter().map(|l| l + "\n").collect()
    }
}

fn line(n: &Node) -> String {
    let head = format!("node {} {} {}", n.id, n.parent, n.kind);
    match n.kind.as_str() {
        "section" => format!("{head} {}", n.text),
        "span" => format!("{head} {} {}", n.style, n.text),
        "list" => format!("{head} {}", if n.ordered { "ordered" } else { "bullet" }),
        "table" => format!("{head} {}", n.columns),
        _ => head,
    }
}

fn num(s: &str) -> i64 {
    s.parse().unwrap_or(0)
}

type Store = (BTreeMap<String, Doc>, BTreeSet<i64>, BTreeSet<i64>);

fn parse(text: &str) -> Store {
    let (mut docs, mut snags, mut stalls) = (BTreeMap::new(), BTreeSet::new(), BTreeSet::new());
    let mut cur: Option<String> = None;
    for ln in text.split('\n') {
        let f: Vec<&str> = ln.split(' ').collect();
        match f.as_slice() {
            ["doc", name, next, ..] => {
                docs.insert(name.to_string(), Doc::new(num(next)));
                cur = Some(name.to_string());
            }
            ["node", _, _, _, ..] => {
                let Some(d) = cur.as_ref().and_then(|c| docs.get_mut(c)) else { continue };
                let p: Vec<&str> = ln.splitn(5, ' ').collect();
                let mut n = Node::new(num(p[1]), num(p[2]), p[3]);
                let rest = p.get(4).copied().unwrap_or("");
                match p[3] {
                    "section" => n.text = rest.to_string(),
                    "span" => {
                        let (style, text) = rest.split_once(' ').unwrap_or((rest, ""));
                        n.style = style.to_string();
                        n.text = text.to_string();
                    }
                    "list" => n.ordered = rest == "ordered",
                    "table" => n.columns = num(rest),
                    _ => {}
                }
                let (id, parent) = (n.id, n.parent);
                d.nodes.insert(id, n);
                if parent == 0 {
                    d.root = id;
                } else if let Some(pn) = d.nodes.get_mut(&parent) {
                    pn.kids.push(id);
                }
            }
            ["attr", id, key, value, ..] => {
                if let Some(n) = cur.as_ref().and_then(|c| docs.get_mut(c)).and_then(|d| d.nodes.get_mut(&num(id))) {
                    n.attrs.insert(key.to_string(), value.to_string());
                }
            }
            ["snag", n, ..] => {
                snags.insert(num(n));
            }
            ["stall", n, ..] => {
                stalls.insert(num(n));
            }
            _ => {}
        }
    }
    (docs, snags, stalls)
}

fn chars_ok(s: &str, lo: usize, hi: usize, ok: impl Fn(u8) -> bool) -> bool {
    (lo..=hi).contains(&s.len()) && s.bytes().all(ok)
}

fn invalid<T>(what: &str, s: impl fmt::Debug) -> Result<T, Error> {
    Err(Error::Invalid(format!("bad {what} {s:?}")))
}

fn check_name(s: &str) -> Result<(), Error> {
    if chars_ok(s, 1, 16, |b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_') { Ok(()) } else { invalid("document name", s) }
}

fn check_text(s: &str) -> Result<(), Error> {
    if chars_ok(s, 1, 64, |b| (32..=126).contains(&b)) { Ok(()) } else { invalid("text", s) }
}

fn check_key(s: &str) -> Result<(), Error> {
    if chars_ok(s, 1, 16, |b| b.is_ascii_lowercase() || b.is_ascii_digit() || b"_-".contains(&b)) { Ok(()) } else { invalid("key", s) }
}

fn check_value(s: &str) -> Result<(), Error> {
    if chars_ok(s, 1, 32, |b| b.is_ascii_lowercase() || b.is_ascii_digit() || b"_.:-".contains(&b)) { Ok(()) } else { invalid("value", s) }
}

fn check_style(s: &str) -> Result<(), Error> {
    if STYLES.contains(&s) { Ok(()) } else { invalid("style", s) }
}

fn check_limit(v: i64, hi: i64) -> Result<(), Error> {
    if (1..=hi).contains(&v) { Ok(()) } else { invalid("limit", v) }
}

fn check_index(index: i64, count: usize) -> Result<(), Error> {
    if (-1..=count as i64).contains(&index) { Ok(()) } else { invalid("index", index) }
}

fn nesting<T>(why: String) -> Result<T, Error> {
    Err(Error::Nesting(why))
}

fn set_attr(n: &mut Node, key: &str, value: &str) -> Result<(), Error> {
    if !n.attrs.contains_key(key) && n.attrs.len() >= MAX_ATTRS {
        return Err(Error::Invalid(format!("node {} has {MAX_ATTRS} attributes", n.id)));
    }
    n.attrs.insert(key.to_string(), value.to_string());
    Ok(())
}

struct Draft {
    name: String,
    doc: Doc,
    stack: Vec<i64>,
    at: i64,
    fresh: bool,
    closed: bool,
    broken: bool,
    made: i64,
    last: i64,
}

struct Inner {
    docs: BTreeMap<String, Doc>,
    snags: BTreeSet<i64>,
    stalls: BTreeSet<i64>,
    locks: BTreeSet<String>,
    drafts: Vec<Draft>,
    made: i64,
    tried: i64,
    save: Option<&'static str>,
    calls: u64,
}

type Shared = Rc<RefCell<Inner>>;

/// Counts a call, runs it on the store, then saves the store, failed or not.
fn call<T>(shared: &Shared, f: impl FnOnce(&mut Inner) -> Result<T, Error>) -> Result<T, Error> {
    let mut g = shared.borrow_mut();
    g.calls += 1;
    let r = f(&mut g);
    g.persist();
    r
}

impl Inner {
    fn dump(&self) -> String {
        let mut out = String::new();
        for (name, d) in &self.docs {
            out.push_str(&format!("doc {name} {}\n", d.next));
            for (id, _) in d.order(d.root) {
                let n = d.node(id);
                out.push_str(&line(n));
                out.push('\n');
                for (k, v) in &n.attrs {
                    out.push_str(&format!("attr {id} {k} {v}\n"));
                }
            }
        }
        out
    }

    fn persist(&self) {
        if let Some(path) = self.save {
            let _ = std::fs::write(path, format!("{}calls {}\n", self.dump(), self.calls));
        }
    }

    fn doc(&self, name: &str) -> Result<&Doc, Error> {
        self.docs.get(name).ok_or_else(|| Error::NotFound(format!("no document {name}")))
    }

    fn writable(&self, name: &str) -> Result<(), Error> {
        if self.locks.contains(name) { Err(Error::Conflict(format!("document {name} is locked"))) } else { Ok(()) }
    }

    /// The shared checks after the call's own argument checks: the document,
    /// its lock when writing, then the node.
    fn locate(&mut self, name: &str, id: i64, write: bool) -> Result<&mut Doc, Error> {
        self.doc(name)?;
        if write {
            self.writable(name)?;
        }
        let d = self.docs.get_mut(name).unwrap();
        if !d.nodes.contains_key(&id) {
            return Err(Error::NotFound(format!("no node {id}")));
        }
        Ok(d)
    }

    fn start(&mut self, name: &str) -> Result<usize, Error> {
        check_name(name)?;
        if self.docs.contains_key(name) {
            return Err(Error::Conflict(format!("document {name} exists")));
        }
        self.writable(name)?;
        let mut doc = Doc::new(1);
        doc.add(0, "root", -1);
        let root = doc.root;
        Ok(self.open_draft(name, doc, root, -1, true))
    }

    fn open_draft(&mut self, name: &str, doc: Doc, base: i64, at: i64, fresh: bool) -> usize {
        self.locks.insert(name.to_string());
        self.drafts.push(Draft {
            name: name.to_string(),
            doc,
            stack: vec![base],
            at,
            fresh,
            closed: false,
            broken: false,
            made: 0,
            last: 0,
        });
        self.drafts.len() - 1
    }

    fn live(&self, slot: usize) -> Result<(), Error> {
        let d = &self.drafts[slot];
        if d.closed {
            return Err(Error::Invalid("builder is closed".into()));
        }
        if d.broken {
            return Err(Error::Broken("builder is broken".into()));
        }
        Ok(())
    }

    fn fits(&self, slot: usize, kind: &str) -> Result<(), Error> {
        let d = &self.drafts[slot];
        let top = d.doc.node(*d.stack.last().unwrap());
        if !holds(&top.kind, kind) {
            return nesting(format!("a {kind} cannot go in a {}", top.kind));
        }
        if kind == "cell" && top.kids.len() as i64 >= d.doc.columns_of_row(top.id) {
            return nesting("the row is full".into());
        }
        Ok(())
    }

    fn make(&mut self, slot: usize, kind: &str) -> Result<&mut Node, Error> {
        self.made += 1;
        if self.snags.contains(&self.made) {
            self.drafts[slot].broken = true;
            return Err(Error::Broken("the store failed to create a node".into()));
        }
        let d = &mut self.drafts[slot];
        let mut at = -1;
        if d.stack.len() == 1 && d.at >= 0 {
            at = d.at;
            d.at += 1;
        }
        let parent = *d.stack.last().unwrap();
        d.made += 1;
        let n = d.doc.add(parent, kind, at);
        d.last = n.id;
        Ok(n)
    }

    fn open(&mut self, slot: usize, kind: &str, arg: Result<(), Error>, set: impl FnOnce(&mut Node)) -> Result<(), Error> {
        self.live(slot)?;
        arg?;
        self.fits(slot, kind)?;
        let n = self.make(slot, kind)?;
        set(n);
        let id = n.id;
        self.drafts[slot].stack.push(id);
        Ok(())
    }

    fn close(&mut self, slot: usize, kind: &str) -> Result<(), Error> {
        self.live(slot)?;
        let d = &mut self.drafts[slot];
        let top = d.doc.node(*d.stack.last().unwrap());
        if d.stack.len() == 1 || top.kind != kind {
            return nesting(format!("the innermost open node is not a {kind}"));
        }
        if kind == "row" && top.kids.len() as i64 != d.doc.columns_of_row(top.id) {
            return nesting("the row is not full".into());
        }
        d.stack.pop();
        Ok(())
    }

    fn span(&mut self, slot: usize, text: &str, style: &str) -> Result<(), Error> {
        let n = self.make(slot, "span")?;
        n.text = text.to_string();
        n.style = style.to_string();
        Ok(())
    }

    fn add_span(&mut self, slot: usize, text: &str, style: &str) -> Result<(), Error> {
        self.live(slot)?;
        check_text(text)?;
        check_style(style)?;
        self.fits(slot, "span")?;
        self.span(slot, text, style)
    }

    fn whole(&mut self, slot: usize, kind: &str, text: &str) -> Result<(), Error> {
        self.live(slot)?;
        check_text(text)?;
        self.fits(slot, kind)?;
        let id = self.make(slot, kind)?.id;
        self.drafts[slot].stack.push(id);
        let r = self.span(slot, text, "plain");
        self.drafts[slot].stack.pop();
        r
    }

    fn seal(&mut self, slot: usize) -> Result<i64, Error> {
        self.live(slot)?;
        if self.drafts[slot].stack.len() > 1 {
            return nesting("a node is still open".into());
        }
        self.tried += 1;
        if self.stalls.contains(&self.tried) {
            return Err(Error::Busy("the store is busy".into()));
        }
        let doc = self.drafts[slot].doc.clone();
        let name = self.drafts[slot].name.clone();
        self.docs.insert(name, doc);
        self.discard(slot);
        Ok(self.drafts[slot].made)
    }

    fn graft(&mut self, name: &str, parent: i64, index: i64) -> Result<usize, Error> {
        check_name(name)?;
        let d = self.locate(name, parent, true)?;
        let p = d.node(parent);
        if p.kind == "span" {
            return nesting("a span holds no nodes".into());
        }
        check_index(index, p.kids.len())?;
        let copy = d.clone();
        Ok(self.open_draft(name, copy, parent, index, false))
    }

    fn discard(&mut self, slot: usize) {
        self.drafts[slot].closed = true;
        let name = self.drafts[slot].name.clone();
        self.locks.remove(&name);
    }
}

/// Collects new nodes in a private copy of a document until committed.
pub struct Builder {
    shared: Shared,
    slot: usize,
}

pub struct Client {
    shared: Shared,
}

impl Builder {
    fn step(&mut self, f: impl FnOnce(&mut Inner, usize) -> Result<(), Error>) -> Result<&mut Self, Error> {
        let slot = self.slot;
        call(&self.shared, |g| f(g, slot))?;
        Ok(self)
    }

    fn opener(&mut self, kind: &str) -> Result<&mut Self, Error> {
        self.step(|g, s| g.open(s, kind, Ok(()), |_| {}))
    }

    fn closer(&mut self, kind: &str) -> Result<&mut Self, Error> {
        self.step(|g, s| g.close(s, kind))
    }

    /// Saves the builder's work and returns how many nodes it made.
    pub fn @@dw_commit(&mut self) -> Result<i64, Error> {
        let slot = self.slot;
        call(&self.shared, |g| g.seal(slot))
    }

    /// Throws the builder's work away.
    pub fn @@dw_abandon(&mut self) -> Result<(), Error> {
        let slot = self.slot;
        call(&self.shared, |g| {
            if g.drafts[slot].closed {
                return Err(Error::Invalid("builder is closed".into()));
            }
            g.discard(slot);
            Ok(())
        })
    }

    /// Opens a section with this title.
    pub fn @@dw_open_section(&mut self, «title: &str») -> Result<&mut Self, Error> {
        self.step(|g, s| g.open(s, "section", check_text(title), |n| n.text = title.to_string()))
    }

    /// Closes the innermost open node, a section.
    pub fn @@dw_close_section(&mut self) -> Result<&mut Self, Error> {
        self.closer("section")
    }

    /// Opens an empty paragraph.
    pub fn @@dw_open_para(&mut self) -> Result<&mut Self, Error> {
        self.opener("para")
    }

    /// Closes the innermost open node, a paragraph.
    pub fn @@dw_close_para(&mut self) -> Result<&mut Self, Error> {
        self.closer("para")
    }

    /// Opens an ordered or bullet list.
    pub fn @@dw_open_list(&mut self, «ordered: bool») -> Result<&mut Self, Error> {
        self.step(|g, s| g.open(s, "list", Ok(()), |n| n.ordered = ordered))
    }

    /// Closes the innermost open node, a list.
    pub fn @@dw_close_list(&mut self) -> Result<&mut Self, Error> {
        self.closer("list")
    }

    /// Opens an item.
    pub fn @@dw_open_item(&mut self) -> Result<&mut Self, Error> {
        self.opener("item")
    }

    /// Closes the innermost open node, an item.
    pub fn @@dw_close_item(&mut self) -> Result<&mut Self, Error> {
        self.closer("item")
    }

    /// Opens a table with 1 to 8 columns.
    pub fn @@dw_open_table(&mut self, «columns: i64») -> Result<&mut Self, Error> {
        let arg = if (1..=8).contains(&columns) { Ok(()) } else { invalid("column count", columns) };
        self.step(|g, s| g.open(s, "table", arg, |n| n.columns = columns))
    }

    /// Closes the innermost open node, a table.
    pub fn @@dw_close_table(&mut self) -> Result<&mut Self, Error> {
        self.closer("table")
    }

    /// Opens a row.
    pub fn @@dw_open_row(&mut self) -> Result<&mut Self, Error> {
        self.opener("row")
    }

    /// Closes the innermost open node, a full row.
    pub fn @@dw_close_row(&mut self) -> Result<&mut Self, Error> {
        self.closer("row")
    }

    /// Opens a cell.
    pub fn @@dw_open_cell(&mut self) -> Result<&mut Self, Error> {
        self.opener("cell")
    }

    /// Closes the innermost open node, a cell.
    pub fn @@dw_close_cell(&mut self) -> Result<&mut Self, Error> {
        self.closer("cell")
    }

    /// Adds a plain span.
    pub fn @@dw_plain(&mut self, «text: &str») -> Result<&mut Self, Error> {
        self.step(|g, s| g.add_span(s, text, "plain"))
    }

    /// Adds a span with this style.
    pub fn @@dw_styled(&mut self, «text: &str, style: &str») -> Result<&mut Self, Error> {
        self.step(|g, s| g.add_span(s, text, style))
    }

    /// Adds a paragraph holding one plain span.
    pub fn @@dw_para(&mut self, «text: &str») -> Result<&mut Self, Error> {
        self.step(|g, s| g.whole(s, "para", text))
    }

    /// Adds an item holding one plain span.
    pub fn @@dw_item(&mut self, «text: &str») -> Result<&mut Self, Error> {
        self.step(|g, s| g.whole(s, "item", text))
    }

    /// Adds a cell holding one plain span.
    pub fn @@dw_cell(&mut self, «text: &str») -> Result<&mut Self, Error> {
        self.step(|g, s| g.whole(s, "cell", text))
    }

    /// Sets an attribute on the innermost open node.
    pub fn @@dw_attr(&mut self, «key: &str, value: &str») -> Result<&mut Self, Error> {
        self.step(|g, s| {
            g.live(s)?;
            check_key(key)?;
            check_value(value)?;
            let d = &mut g.drafts[s];
            if d.stack.len() == 1 && !d.fresh {
                return nesting("the graft's base is not the builder's".into());
            }
            let top = *d.stack.last().unwrap();
            set_attr(d.doc.nodes.get_mut(&top).unwrap(), key, value)
        })
    }

    /// The id of the last node this builder made, 0 before the first.
    pub fn @@dw_last_id(&mut self) -> Result<i64, Error> {
        let slot = self.slot;
        call(&self.shared, |g| {
            g.live(slot)?;
            Ok(g.drafts[slot].last)
        })
    }
}

impl Client {
    fn read<T>(&mut self, name: &str, id: i64, f: impl FnOnce(&Doc, &Node) -> Result<T, Error>) -> Result<T, Error> {
        call(&self.shared, |g| {
            check_name(name)?;
            let d = g.locate(name, id, false)?;
            f(d, d.node(id))
        })
    }

    fn edit<T>(&mut self, name: &str, id: i64, args: Result<(), Error>, f: impl FnOnce(&mut Doc, i64) -> Result<T, Error>) -> Result<T, Error> {
        call(&self.shared, |g| {
            check_name(name)?;
            args?;
            let d = g.locate(name, id, true)?;
            f(d, id)
        })
    }

    /// Up to limit document names after `after`, ascending.
    pub fn @@dw_docs(&mut self, «after: &str, limit: i64») -> Result<Vec<String>, Error> {
        call(&self.shared, |g| {
            check_limit(limit, 50)?;
            Ok(g.docs.keys().filter(|n| n.as_str() > after).take(limit as usize).cloned().collect())
        })
    }

    /// Whether a document exists.
    pub fn @@dw_exists(&mut self, «name: &str») -> Result<bool, Error> {
        call(&self.shared, |g| {
            check_name(name)?;
            Ok(g.docs.contains_key(name))
        })
    }

    /// Deletes a document.
    pub fn @@dw_drop(&mut self, «name: &str») -> Result<(), Error> {
        call(&self.shared, |g| {
            check_name(name)?;
            g.doc(name)?;
            g.writable(name)?;
            g.docs.remove(name);
            Ok(())
        })
    }

    /// Copies a document to a new name, ids and counter included.
    pub fn @@dw_copy(&mut self, «src: &str, dst: &str») -> Result<(), Error> {
        call(&self.shared, |g| {
            check_name(src)?;
            check_name(dst)?;
            let d = g.doc(src)?.clone();
            g.writable(dst)?;
            if g.docs.contains_key(dst) {
                return Err(Error::Conflict(format!("document {dst} exists")));
            }
            g.docs.insert(dst.to_string(), d);
            Ok(())
        })
    }

    /// Renames a document.
    pub fn @@dw_rename(&mut self, «src: &str, dst: &str») -> Result<(), Error> {
        call(&self.shared, |g| {
            check_name(src)?;
            check_name(dst)?;
            g.doc(src)?;
            g.writable(src)?;
            g.writable(dst)?;
            if g.docs.contains_key(dst) {
                return Err(Error::Conflict(format!("document {dst} exists")));
            }
            let d = g.docs.remove(src).unwrap();
            g.docs.insert(dst.to_string(), d);
            Ok(())
        })
    }

    /// The number of nodes in a document, root included.
    pub fn @@dw_size(&mut self, «name: &str») -> Result<i64, Error> {
        call(&self.shared, |g| {
            check_name(name)?;
            Ok(g.doc(name)?.nodes.len() as i64)
        })
    }

    /// The rendering of a node.
    pub fn @@dw_render(&mut self, «name: &str, id: i64») -> Result<String, Error> {
        self.read(name, id, |d, n| Ok(d.render(n.id)))
    }

    /// A builder for a new document.
    pub fn @@dw_begin(&mut self, «name: &str») -> Result<Builder, Error> {
        let slot = call(&self.shared, |g| g.start(name))?;
        Ok(Builder { shared: self.shared.clone(), slot })
    }

    /// A builder that inserts into node parent of a saved document.
    pub fn @@dw_graft(&mut self, «name: &str, parent: i64, index: i64») -> Result<Builder, Error> {
        let slot = call(&self.shared, |g| g.graft(name, parent, index))?;
        Ok(Builder { shared: self.shared.clone(), slot })
    }

    /// Runs plan on a builder for a new document and commits it when the plan succeeds.
    pub fn @@dw_build(&mut self, «name: &str, plan: impl Plan») -> Result<i64, Error> {
        let slot = {
            let mut g = self.shared.borrow_mut();
            g.calls += 1;
            match g.start(name) {
                Ok(slot) => slot,
                Err(e) => {
                    g.persist();
                    return Err(e);
                }
            }
        };
        let mut b = Builder { shared: self.shared.clone(), slot };
        let r = plan(&mut b).and_then(|()| self.shared.borrow_mut().seal(slot));
        let mut g = self.shared.borrow_mut();
        if !g.drafts[slot].closed {
            g.discard(slot);
        }
        g.persist();
        r
    }

    /// The id of the root.
    pub fn @@dw_root(&mut self, «name: &str») -> Result<i64, Error> {
        call(&self.shared, |g| {
            check_name(name)?;
            Ok(g.doc(name)?.root)
        })
    }

    /// The id of the node's parent, 0 for the root.
    pub fn @@dw_parent(&mut self, «name: &str, id: i64») -> Result<i64, Error> {
        self.read(name, id, |_, n| Ok(n.parent))
    }

    /// The ids of the node's children, in order.
    pub fn @@dw_children(&mut self, «name: &str, id: i64») -> Result<Vec<i64>, Error> {
        self.read(name, id, |_, n| Ok(n.kids.clone()))
    }

    /// The node's kind.
    pub fn @@dw_kind(&mut self, «name: &str, id: i64») -> Result<String, Error> {
        self.read(name, id, |_, n| Ok(n.kind.clone()))
    }

    /// A section's title or a span's text.
    pub fn @@dw_text_of(&mut self, «name: &str, id: i64») -> Result<String, Error> {
        self.read(name, id, |_, n| match n.kind.as_str() {
            "section" | "span" => Ok(n.text.clone()),
            k => nesting(format!("a {k} has no text of its own")),
        })
    }

    /// A span's style.
    pub fn @@dw_style_of(&mut self, «name: &str, id: i64») -> Result<String, Error> {
        self.read(name, id, |_, n| if n.kind == "span" { Ok(n.style.clone()) } else { nesting(format!("a {} has no style", n.kind)) })
    }

    /// Up to limit (id, depth, kind) steps in document order after node `after` (0: from the root).
    pub fn @@dw_walk(&mut self, «name: &str, after: i64, limit: i64») -> Result<Vec<(i64, i64, String)>, Error> {
        call(&self.shared, |g| {
            check_name(name)?;
            check_limit(limit, 50)?;
            let d = g.doc(name)?;
            if after != 0 && !d.nodes.contains_key(&after) {
                return Err(Error::NotFound(format!("no node {after}")));
            }
            let order = d.order(d.root);
            let start = if after == 0 { 0 } else { order.iter().position(|(id, _)| *id == after).unwrap() + 1 };
            Ok(order[start..].iter().take(limit as usize).map(|(id, depth)| (*id, *depth, d.node(*id).kind.clone())).collect())
        })
    }

    /// The ids of the nodes whose attribute key is value, in document order.
    pub fn @@dw_find(&mut self, «name: &str, key: &str, value: &str») -> Result<Vec<i64>, Error> {
        call(&self.shared, |g| {
            check_name(name)?;
            check_key(key)?;
            check_value(value)?;
            let d = g.doc(name)?;
            Ok(d.order(d.root).into_iter().map(|(id, _)| id).filter(|id| d.node(*id).attrs.get(key).is_some_and(|v| v == value)).collect())
        })
    }

    /// The node's value for key.
    pub fn @@dw_get_attr(&mut self, «name: &str, id: i64, key: &str») -> Result<String, Error> {
        call(&self.shared, |g| {
            check_name(name)?;
            check_key(key)?;
            let d = g.locate(name, id, false)?;
            d.node(id).attrs.get(key).cloned().ok_or_else(|| Error::NotFound(format!("node {id} has no {key}")))
        })
    }

    /// The node's attributes by ascending key.
    pub fn @@dw_attrs(&mut self, «name: &str, id: i64») -> Result<Vec<(String, String)>, Error> {
        self.read(name, id, |_, n| Ok(n.attrs.iter().map(|(k, v)| (k.clone(), v.clone())).collect()))
    }

    /// Sets an attribute.
    pub fn @@dw_set_attr(&mut self, «name: &str, id: i64, key: &str, value: &str») -> Result<(), Error> {
        let args = check_key(key).and_then(|()| check_value(value));
        self.edit(name, id, args, |d, id| set_attr(d.nodes.get_mut(&id).unwrap(), key, value))
    }

    /// Removes an attribute.
    pub fn @@dw_del_attr(&mut self, «name: &str, id: i64, key: &str») -> Result<(), Error> {
        self.edit(name, id, check_key(key), |d, id| {
            d.nodes.get_mut(&id).unwrap().attrs.remove(key).map(|_| ()).ok_or_else(|| Error::NotFound(format!("node {id} has no {key}")))
        })
    }

    /// Sets a section's title or a span's text, or replaces an inline holder's spans.
    pub fn @@dw_set_text(&mut self, «name: &str, id: i64, text: &str») -> Result<(), Error> {
        self.edit(name, id, check_text(text), |d, id| {
            let kind = d.node(id).kind.clone();
            match kind.as_str() {
                "section" | "span" => d.nodes.get_mut(&id).unwrap().text = text.to_string(),
                "para" | "item" | "cell" => {
                    let kids = std::mem::take(&mut d.nodes.get_mut(&id).unwrap().kids);
                    for k in kids {
                        d.nodes.remove(&k);
                    }
                    d.add(id, "span", -1).text = text.to_string();
                }
                k => return nesting(format!("a {k} has no text")),
            }
            Ok(())
        })
    }

    /// Sets a span's style.
    pub fn @@dw_restyle(&mut self, «name: &str, id: i64, style: &str») -> Result<(), Error> {
        self.edit(name, id, check_style(style), |d, id| {
            let n = d.nodes.get_mut(&id).unwrap();
            if n.kind != "span" {
                return nesting(format!("a {} has no style", n.kind));
            }
            n.style = style.to_string();
            Ok(())
        })
    }

    /// Inserts a paragraph holding one plain span and returns its id.
    pub fn @@dw_insert_para(&mut self, «name: &str, parent: i64, index: i64, text: &str») -> Result<i64, Error> {
        self.edit(name, parent, check_text(text), |d, parent| {
            let p = d.node(parent);
            if !holds(&p.kind, "para") {
                return nesting(format!("a {} cannot hold a para", p.kind));
            }
            check_index(index, p.kids.len())?;
            let para = d.add(parent, "para", index).id;
            d.add(para, "span", -1).text = text.to_string();
            Ok(para)
        })
    }

    /// Deletes a node and everything in it; returns how many nodes went.
    pub fn @@dw_delete(&mut self, «name: &str, id: i64») -> Result<i64, Error> {
        self.edit(name, id, Ok(()), |d, id| {
            let n = d.node(id);
            if n.kind == "root" || n.kind == "cell" {
                return nesting(format!("a {} cannot be deleted", n.kind));
            }
            let parent = n.parent;
            let gone = d.order(id);
            d.nodes.get_mut(&parent).unwrap().kids.retain(|k| *k != id);
            for (g, _) in &gone {
                d.nodes.remove(g);
            }
            Ok(gone.len() as i64)
        })
    }

    /// Moves a node, with everything in it, to position index under a new parent.
    pub fn @@dw_move(&mut self, «name: &str, id: i64, parent: i64, index: i64») -> Result<(), Error> {
        self.edit(name, id, Ok(()), |d, id| {
            if !d.nodes.contains_key(&parent) {
                return Err(Error::NotFound(format!("no node {parent}")));
            }
            let n = d.node(id);
            if n.kind == "root" || n.kind == "cell" {
                return nesting(format!("a {} cannot be moved", n.kind));
            }
            let mut up = parent;
            while up != 0 {
                if up == id {
                    return nesting("cannot move a node into itself".into());
                }
                up = d.node(up).parent;
            }
            let p = d.node(parent);
            if !holds(&p.kind, &n.kind) {
                return nesting(format!("a {} cannot go in a {}", n.kind, p.kind));
            }
            if n.kind == "row" && p.columns != d.columns_of_row(id) {
                return nesting("the tables have different column counts".into());
            }
            let count = p.kids.len() - usize::from(p.kids.contains(&id));
            check_index(index, count)?;
            let old = n.parent;
            d.nodes.get_mut(&old).unwrap().kids.retain(|k| *k != id);
            let kids = &mut d.nodes.get_mut(&parent).unwrap().kids;
            if index < 0 {
                kids.push(id);
            } else {
                kids.insert(index as usize, id);
            }
            d.nodes.get_mut(&id).unwrap().parent = parent;
            Ok(())
        })
    }
}

/// Loads the store. Not counted as a call.
pub fn connect() -> Client {
    let text = std::fs::read_to_string(FIXTURE).unwrap_or_default();
    let (docs, snags, stalls) = parse(&text);
    let inner = Inner {
        docs,
        snags,
        stalls,
        locks: BTreeSet::new(),
        drafts: Vec::new(),
        made: 0,
        tried: 0,
        save: Some(STATE),
        calls: 0,
    };
    Client { shared: Rc::new(RefCell::new(inner)) }
}
