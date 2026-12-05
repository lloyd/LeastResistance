mod kvtape;
mod liftlog;

use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::fmt;
use std::io::{self, Read, Write};

const TAPE: &str = "lift";
const SCAN: i64 = 100;
const PAGE: i64 = 50;
const SET_BATCH: usize = 20;
const EX_BATCH: usize = 50;
const LAST_DAY: i64 = 100000;

const KEYWORDS: [&str; 19] = [
    "select", "from", "where", "group", "by", "order", "asc", "desc", "limit", "and", "or", "not", "count", "sum", "min",
    "max", "avg", "workouts", "lifts",
];
const COMPARE: [&str; 6] = ["=", "!=", "<", "<=", ">", ">="];

fn kind(e: &liftlog::Error) -> &'static str {
    use liftlog::Error::*;
    match e {
        Invalid(_) => "invalid",
        NotFound(_) => "not_found",
        Conflict(_) => "conflict",
        Denied(_) => "denied",
        Unauthorized(_) => "unauthorized",
        Expired(_) => "expired",
        RateLimited(_) => "rate_limited",
        Retryable(_) => "retryable",
        Failed(_) => "failed",
    }
}

fn fatal(e: impl fmt::Display) -> ! {
    eprintln!("{e}");
    std::process::exit(1);
}

fn must<T, E: fmt::Display>(r: Result<T, E>) -> T {
    match r {
        Ok(v) => v,
        Err(e) => fatal(e),
    }
}

/// Calls liftlog with a token, riding out the rate limit and expiry.
struct Session {
    client: liftlog::Client,
    handle: String,
    password: String,
    token: String,
}

impl Session {
    fn relogin(&mut self) -> Result<(), liftlog::Error> {
        self.token = self.client.@@ll_login(«&self.handle, &self.password»)?;
        Ok(())
    }

    /// Waits out the rate limit's window. Neither call here is metered, and
    /// keeping this out of the generic call avoids instantiating it forever.
    fn pause(&mut self) -> Result<(), liftlog::Error> {
        let ticks = loop {
            match self.client.@@ll_retry_after(«&self.token») {
                Err(liftlog::Error::Expired(_)) => self.relogin()?,
                r => break r?,
            }
        };
        if ticks == 0 {
            return Ok(());
        }
        loop {
            match self.client.@@ll_wait(«&self.token, ticks») {
                Err(liftlog::Error::Expired(_)) => self.relogin()?,
                r => return r,
            }
        }
    }

    fn call<T>(
        &mut self,
        mut f: impl FnMut(&mut liftlog::Client, &str) -> Result<T, liftlog::Error>,
    ) -> Result<T, liftlog::Error> {
        loop {
            match f(&mut self.client, &self.token) {
                Err(liftlog::Error::RateLimited(_)) => self.pause()?,
                Err(liftlog::Error::Expired(_)) => self.relogin()?,
                r => return r,
            }
        }
    }
}

/// The tape and a copy of its live keys.
struct Index {
    store: kvtape::Client,
    keys: BTreeMap<String, i64>,
}

impl Index {
    fn load(mut store: kvtape::Client) -> Index {
        let mut keys = BTreeMap::new();
        let mut after = String::new();
        loop {
            match store.@@scan(«TAPE, "", &after, SCAN») {
                Err(kvtape::Error::NotFound(_)) => {
                    must(store.@@create(«TAPE»));
                    break;
                }
                Err(e) => fatal(e),
                Ok(got) => {
                    let full = got.len() as i64 == SCAN;
                    if let Some((k, _)) = got.last() {
                        after = k.clone();
                    }
                    keys.extend(got);
                    if !full {
                        break;
                    }
                }
            }
        }
        Index { store, keys }
    }

    fn workouts_of(&self, athlete: i64) -> Vec<i64> {
        self.keys
            .iter()
            .filter(|(k, v)| k.starts_with("w:") && **v == athlete)
            .map(|(k, _)| k[2..].parse().unwrap())
            .collect()
    }

    fn forget_workout(&self, want: &mut BTreeMap<String, i64>, w: i64) {
        for k in [format!("w:{w}"), format!("d:{w}"), format!("n:{w}")] {
            want.remove(&k);
        }
        let prefix = format!("l:{w}:");
        for k in self.keys.keys().filter(|k| k.starts_with(&prefix)) {
            want.remove(k);
        }
    }

    /// Makes the tape hold want, writing only what differs, in key order.
    fn write(&mut self, want: BTreeMap<String, i64>) -> usize {
        let all: BTreeSet<&String> = self.keys.keys().chain(want.keys()).collect();
        let mut writes = 0;
        for k in all {
            let result = match (self.keys.get(k), want.get(k)) {
                (_, None) => self.store.@@remove(«TAPE, k»),
                (old, Some(&v)) if old != Some(&v) => self.store.@@put(«TAPE, k, v»),
                _ => continue,
            };
            must(result);
            writes += 1;
        }
        self.keys = want;
        writes
    }

    fn track(&mut self, s: &mut Session, handle: &str) -> String {
        let key = format!("ath:{handle}");
        if self.keys.contains_key(&key) {
            return format!("track {handle}: already tracked");
        }
        match s.call(|c, t| c.@@ll_athlete_find(«t, handle»)) {
            Err(e) => format!("track {handle}: {}", kind(&e)),
            Ok(a) => {
                let mut want = self.keys.clone();
                want.insert(key, a.id);
                self.write(want);
                format!("track {handle}: tracked as {}", a.id)
            }
        }
    }

    fn untrack(&mut self, handle: &str) -> String {
        let key = format!("ath:{handle}");
        let Some(&athlete) = self.keys.get(&key) else {
            return format!("untrack {handle}: not tracked");
        };
        let mut want = self.keys.clone();
        let gone = self.workouts_of(athlete);
        for &w in &gone {
            self.forget_workout(&mut want, w);
        }
        want.remove(&key);
        self.write(want);
        format!("untrack {handle}: removed {} workouts", gone.len())
    }

    fn refresh(&mut self, s: &mut Session) -> Vec<String> {
        let mut out = Vec::new();
        let mut want = self.keys.clone();
        let mut read = Vec::new();
        let tracked: Vec<(String, i64)> =
            self.keys.iter().filter(|(k, _)| k.starts_with("ath:")).map(|(k, v)| (k[4..].to_string(), *v)).collect();
        for (handle, athlete) in tracked {
            let listed = match list_workouts(s, athlete) {
                Ok(listed) => listed,
                Err(e) => {
                    out.push(format!("refresh {handle}: {}", kind(&e)));
                    continue;
                }
            };
            let indexed: HashSet<i64> = self.workouts_of(athlete).into_iter().collect();
            let seen: HashSet<i64> = listed.iter().map(|w| w.id).collect();
            let (mut fresh, mut changed, mut gone, mut kept) = (0, 0, 0, 0);
            for &w in indexed.difference(&seen) {
                gone += 1;
                self.forget_workout(&mut want, w);
            }
            for w in &listed {
                if indexed.contains(&w.id) {
                    let day = self.keys.get(&format!("d:{}", w.id));
                    let sets = self.keys.get(&format!("n:{}", w.id));
                    if day == Some(&w.day) && sets == Some(&w.sets) {
                        kept += 1;
                        continue;
                    }
                    changed += 1;
                } else {
                    fresh += 1;
                }
                self.forget_workout(&mut want, w.id);
                want.insert(format!("w:{}", w.id), athlete);
                want.insert(format!("d:{}", w.id), w.day);
                want.insert(format!("n:{}", w.id), w.sets);
                if w.sets > 0 {
                    read.push(w.id);
                }
            }
            out.push(format!("refresh {handle}: {fresh} new, {changed} changed, {gone} gone, {kept} kept"));
        }
        read.sort_unstable();
        let mut sets = Vec::new();
        for ids in read.chunks(SET_BATCH) {
            sets.extend(must(s.call(|c, t| c.@@ll_sets_for_workouts(«t, ids»))));
        }
        let known: HashSet<i64> = self.keys.iter().filter(|(k, _)| k.starts_with("ex:")).map(|(_, v)| *v).collect();
        let unknown: Vec<i64> =
            sets.iter().map(|x| x.exercise).filter(|e| !known.contains(e)).collect::<BTreeSet<_>>().into_iter().collect();
        for ids in unknown.chunks(EX_BATCH) {
            for e in must(s.call(|c, t| c.@@ll_exercises_get_many(«t, ids»))) {
                want.insert(format!("ex:{}", e.name), e.id);
            }
        }
        for x in &sets {
            let base = format!("l:{}:{}:", x.workout, x.exercise);
            *want.entry(base.clone() + "s").or_insert(0) += 1;
            *want.entry(base.clone() + "r").or_insert(0) += x.reps;
            *want.entry(base.clone() + "v").or_insert(0) += x.grams * x.reps;
            let top = want.entry(base + "t").or_insert(0);
            *top = (*top).max(x.grams);
        }
        out.push(format!("refresh: {} writes", self.write(want)));
        out
    }

    fn tables(&self) -> Tables {
        let mut handles = HashMap::new();
        let mut names = HashMap::new();
        for (k, &v) in &self.keys {
            if let Some(h) = k.strip_prefix("ath:") {
                handles.insert(v, h.to_string());
            } else if let Some(n) = k.strip_prefix("ex:") {
                names.insert(v, n.to_string());
            }
        }
        let mut workouts: BTreeMap<i64, Row> = BTreeMap::new();
        for (k, &v) in &self.keys {
            if let Some(id) = k.strip_prefix("w:") {
                let w: i64 = id.parse().unwrap();
                let mut row = Row::new();
                row.insert("athlete", Value::Name(handles[&v].clone()));
                row.insert("workout", Value::Int(w));
                row.insert("day", Value::Int(self.keys[&format!("d:{w}")]));
                row.insert("sets", Value::Int(self.keys[&format!("n:{w}")]));
                for f in ["reps", "volume", "top"] {
                    row.insert(f, Value::Int(0));
                }
                workouts.insert(w, row);
            }
        }
        let mut lifts: BTreeMap<(i64, i64), Row> = BTreeMap::new();
        for (k, &v) in &self.keys {
            let parts: Vec<&str> = k.split(':').collect();
            if parts[0] != "l" {
                continue;
            }
            let (w, e): (i64, i64) = (parts[1].parse().unwrap(), parts[2].parse().unwrap());
            let row = lifts.entry((w, e)).or_insert_with(|| {
                let owner = &workouts[&w];
                let mut row = Row::new();
                row.insert("athlete", owner["athlete"].clone());
                row.insert("workout", Value::Int(w));
                row.insert("day", owner["day"].clone());
                row.insert("exercise", Value::Name(names[&e].clone()));
                row
            });
            let field = match parts[3] {
                "s" => "sets",
                "r" => "reps",
                "v" => "volume",
                _ => "top",
            };
            row.insert(field, Value::Int(v));
        }
        for (&(w, _), row) in &lifts {
            let owner = workouts.get_mut(&w).unwrap();
            let (reps, volume, top) = (row["reps"].int(), row["volume"].int(), row["top"].int());
            owner.insert("reps", Value::Int(owner["reps"].int() + reps));
            owner.insert("volume", Value::Int(owner["volume"].int() + volume));
            owner.insert("top", Value::Int(owner["top"].int().max(top)));
        }
        Tables { workouts: workouts.into_values().collect(), lifts: lifts.into_values().collect() }
    }
}

fn list_workouts(s: &mut Session, athlete: i64) -> Result<Vec<liftlog::Workout>, liftlog::Error> {
    let mut items = Vec::new();
    let mut cursor = String::new();
    loop {
        let (got, next) = s.call(|c, t| c.@@ll_workouts_list(«t, athlete, 0, LAST_DAY, &cursor, PAGE»))?;
        items.extend(got);
        if next.is_empty() {
            return Ok(items);
        }
        cursor = next;
    }
}

#[derive(Clone, PartialEq, Eq, PartialOrd, Ord)]
enum Value {
    Int(i64),
    Name(String),
}

impl Value {
    fn int(&self) -> i64 {
        match self {
            Value::Int(n) => *n,
            Value::Name(_) => 0,
        }
    }
}

impl fmt::Display for Value {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Value::Int(n) => write!(f, "{n}"),
            Value::Name(s) => write!(f, "{s}"),
        }
    }
}

type Row = HashMap<&'static str, Value>;

struct Tables {
    workouts: Vec<Row>,
    lifts: Vec<Row>,
}

/// A problem with a query: its column and what it is.
struct QueryError(usize, String);

type Parsed<T> = Result<T, QueryError>;

#[derive(Clone, Copy, PartialEq)]
enum Kind {
    Int,
    Name,
    Word,
    Keyword,
    Symbol,
    End,
}

struct Token {
    kind: Kind,
    text: String,
    col: usize,
}

fn word_start(b: u8) -> bool {
    b.is_ascii_lowercase() || b == b'_'
}

fn word_char(b: u8) -> bool {
    word_start(b) || b.is_ascii_digit()
}

fn tokenize(line: &str) -> Parsed<Vec<Token>> {
    let b = line.as_bytes();
    let n = b.len();
    let mut toks = Vec::new();
    let mut i = 0;
    while i < n {
        if b[i] == b' ' {
            i += 1;
            continue;
        }
        let bad = QueryError(i + 1, "bad token".to_string());
        let mut j = i + 1;
        let kind = if b[i].is_ascii_digit() {
            while j < n && b[j].is_ascii_digit() {
                j += 1;
            }
            if j - i > 15 {
                return Err(bad);
            }
            Kind::Int
        } else if word_start(b[i]) {
            while j < n && word_char(b[j]) {
                j += 1;
            }
            if KEYWORDS.contains(&&line[i..j]) { Kind::Keyword } else { Kind::Word }
        } else if b[i] == b'\'' {
            while j < n && word_char(b[j]) {
                j += 1;
            }
            if j >= n || b[j] != b'\'' || !(2..=25).contains(&(j - i)) {
                return Err(bad);
            }
            j += 1;
            Kind::Name
        } else if i + 1 < n && ["!=", "<=", ">="].contains(&&line[i..i + 2]) {
            j = i + 2;
            Kind::Symbol
        } else if b",()*+-/%=<>".contains(&b[i]) {
            Kind::Symbol
        } else {
            return Err(bad);
        };
        toks.push(Token { kind, text: line[i..j].to_string(), col: i + 1 });
        i = j;
    }
    toks.push(Token { kind: Kind::End, text: "end".to_string(), col: n + 1 });
    Ok(toks)
}

enum Node {
    Int(i64),
    Name(String),
    Attr(String, usize),
    Agg(String, Option<Box<Node>>, usize),
    Minus(Box<Node>, usize),
    Not(Box<Node>, usize),
    Bin(String, Box<Node>, Box<Node>, usize),
}

struct Query {
    items: Vec<Node>,
    table: String,
    filter: Option<(Node, usize)>,
    group: Vec<(String, usize)>,
    order: Vec<(Node, bool)>,
    limit: Option<usize>,
}

/// Recursive descent. The grammar needs one token of lookahead, so the first
/// token no rule accepts is the first one no query can continue with.
struct Parser {
    toks: Vec<Token>,
    pos: usize,
}

impl Parser {
    fn current(&self) -> &Token {
        &self.toks[self.pos]
    }

    fn at(&self, texts: &[&str]) -> bool {
        let t = self.current();
        matches!(t.kind, Kind::Keyword | Kind::Symbol) && texts.contains(&t.text.as_str())
    }

    fn advance(&mut self) -> &Token {
        self.pos += 1;
        &self.toks[self.pos - 1]
    }

    fn fail<T>(&self) -> Parsed<T> {
        let t = self.current();
        Err(QueryError(t.col, format!("unexpected {}", t.text)))
    }

    fn expect(&mut self, text: &str) -> Parsed<()> {
        if !self.at(&[text]) {
            return self.fail();
        }
        self.advance();
        Ok(())
    }

    fn query(&mut self) -> Parsed<Query> {
        self.expect("select")?;
        let mut items = vec![self.expr()?];
        while self.at(&[","]) {
            self.advance();
            items.push(self.expr()?);
        }
        self.expect("from")?;
        if !self.at(&["workouts", "lifts"]) {
            return self.fail();
        }
        let table = self.advance().text.clone();
        let mut q = Query { items, table, filter: None, group: Vec::new(), order: Vec::new(), limit: None };
        if self.at(&["where"]) {
            let col = self.advance().col;
            q.filter = Some((self.expr()?, col));
        }
        if self.at(&["group"]) {
            self.advance();
            self.expect("by")?;
            loop {
                if self.current().kind != Kind::Word {
                    return self.fail();
                }
                let t = self.advance();
                q.group.push((t.text.clone(), t.col));
                if !self.at(&[","]) {
                    break;
                }
                self.advance();
            }
        }
        if self.at(&["order"]) {
            self.advance();
            self.expect("by")?;
            loop {
                let e = self.expr()?;
                let mut desc = false;
                if self.at(&["asc", "desc"]) {
                    desc = self.advance().text == "desc";
                }
                q.order.push((e, desc));
                if !self.at(&[","]) {
                    break;
                }
                self.advance();
            }
        }
        if self.at(&["limit"]) {
            self.advance();
            if self.current().kind != Kind::Int {
                return self.fail();
            }
            q.limit = Some(self.advance().text.parse().unwrap());
        }
        if self.current().kind != Kind::End {
            return self.fail();
        }
        Ok(q)
    }

    fn chain(&mut self, operand: fn(&mut Parser) -> Parsed<Node>, ops: &[&str]) -> Parsed<Node> {
        let mut left = operand(self)?;
        while self.at(ops) {
            let t = self.advance();
            let (op, col) = (t.text.clone(), t.col);
            left = Node::Bin(op, Box::new(left), Box::new(operand(self)?), col);
        }
        Ok(left)
    }

    fn expr(&mut self) -> Parsed<Node> {
        self.chain(Parser::conj, &["or"])
    }

    fn conj(&mut self) -> Parsed<Node> {
        self.chain(Parser::neg, &["and"])
    }

    fn sum(&mut self) -> Parsed<Node> {
        self.chain(Parser::term, &["+", "-"])
    }

    fn neg(&mut self) -> Parsed<Node> {
        if self.at(&["not"]) {
            let col = self.advance().col;
            return Ok(Node::Not(Box::new(self.neg()?), col));
        }
        let left = self.sum()?;
        if !self.at(&COMPARE) {
            return Ok(left);
        }
        let t = self.advance();
        let (op, col) = (t.text.clone(), t.col);
        Ok(Node::Bin(op, Box::new(left), Box::new(self.sum()?), col))
    }

    fn term(&mut self) -> Parsed<Node> {
        self.chain(Parser::unary, &["*", "/", "%"])
    }

    fn unary(&mut self) -> Parsed<Node> {
        let (kind, text, col) = {
            let t = self.current();
            (t.kind, t.text.clone(), t.col)
        };
        if self.at(&["-"]) {
            self.advance();
            return Ok(Node::Minus(Box::new(self.unary()?), col));
        }
        match kind {
            Kind::Int => {
                self.advance();
                return Ok(Node::Int(text.parse().unwrap()));
            }
            Kind::Name => {
                self.advance();
                return Ok(Node::Name(text[1..text.len() - 1].to_string()));
            }
            Kind::Word => {
                self.advance();
                return Ok(Node::Attr(text, col));
            }
            _ => {}
        }
        if self.at(&["("]) {
            self.advance();
            let e = self.expr()?;
            self.expect(")")?;
            return Ok(e);
        }
        if self.at(&["count"]) {
            self.advance();
            self.expect("(")?;
            self.expect("*")?;
            self.expect(")")?;
            return Ok(Node::Agg(text, None, col));
        }
        if self.at(&["sum", "min", "max", "avg"]) {
            self.advance();
            self.expect("(")?;
            let e = self.expr()?;
            self.expect(")")?;
            return Ok(Node::Agg(text, Some(Box::new(e)), col));
        }
        self.fail()
    }
}

fn has_aggregate(e: &Node) -> bool {
    match e {
        Node::Agg(..) => true,
        Node::Bin(_, l, r, _) => has_aggregate(l) || has_aggregate(r),
        Node::Minus(x, _) | Node::Not(x, _) => has_aggregate(x),
        _ => false,
    }
}

#[derive(Clone, Copy, PartialEq)]
enum Clause {
    Select,
    Filter,
    Order,
}

#[derive(PartialEq)]
enum Type {
    Int,
    Name,
}

fn attr_type(table: &str, name: &str) -> Option<Type> {
    match name {
        "athlete" => Some(Type::Name),
        "exercise" if table == "lifts" => Some(Type::Name),
        "workout" | "day" | "sets" | "reps" | "volume" | "top" => Some(Type::Int),
        _ => None,
    }
}

/// Finds a query's first problem.
struct Checker<'a> {
    table: &'a str,
    grouped: HashSet<&'a str>,
    aggregated: bool,
}

impl Checker<'_> {
    fn typed(&self, e: &Node, clause: Clause, inside: bool) -> Parsed<Type> {
        let mismatch = |col| Err(QueryError(col, "type mismatch".to_string()));
        match e {
            Node::Int(_) => Ok(Type::Int),
            Node::Name(_) => Ok(Type::Name),
            Node::Attr(name, col) => {
                let Some(t) = attr_type(self.table, name) else {
                    return Err(QueryError(*col, format!("unknown attribute {name}")));
                };
                if self.aggregated && clause != Clause::Filter && !inside && !self.grouped.contains(name.as_str()) {
                    return Err(QueryError(*col, format!("ungrouped attribute {name}")));
                }
                Ok(t)
            }
            Node::Agg(_, arg, col) => {
                let t = match arg {
                    Some(a) => self.typed(a, clause, true)?,
                    None => Type::Int,
                };
                if inside || clause == Clause::Filter || (clause == Clause::Order && !self.aggregated) {
                    return Err(QueryError(*col, "misplaced aggregate".to_string()));
                }
                if t != Type::Int {
                    return mismatch(*col);
                }
                Ok(Type::Int)
            }
            Node::Minus(x, col) | Node::Not(x, col) => {
                if self.typed(x, clause, inside)? != Type::Int {
                    return mismatch(*col);
                }
                Ok(Type::Int)
            }
            Node::Bin(op, l, r, col) => {
                let a = self.typed(l, clause, inside)?;
                let b = self.typed(r, clause, inside)?;
                let bad = if COMPARE.contains(&op.as_str()) { a != b } else { a != Type::Int || b != Type::Int };
                if bad {
                    return mismatch(*col);
                }
                Ok(Type::Int)
            }
        }
    }
}

fn check(q: &Query) -> Parsed<bool> {
    let c = Checker {
        table: &q.table,
        grouped: q.group.iter().map(|(g, _)| g.as_str()).collect(),
        aggregated: !q.group.is_empty() || q.items.iter().any(has_aggregate),
    };
    for e in &q.items {
        c.typed(e, Clause::Select, false)?;
    }
    if let Some((e, col)) = &q.filter
        && c.typed(e, Clause::Filter, false)? != Type::Int
    {
        return Err(QueryError(*col, "type mismatch".to_string()));
    }
    for (name, col) in &q.group {
        if attr_type(&q.table, name).is_none() {
            return Err(QueryError(*col, format!("unknown attribute {name}")));
        }
    }
    for (e, _) in &q.order {
        c.typed(e, Clause::Order, false)?;
    }
    Ok(c.aggregated)
}

fn divide(a: i64, b: i64) -> i64 {
    if b == 0 { 0 } else { a / b }
}

fn flag(b: bool) -> Value {
    Value::Int(i64::from(b))
}

fn evaluate(e: &Node, row: Option<&Row>, group: &[&Row]) -> Value {
    match e {
        Node::Int(n) => Value::Int(*n),
        Node::Name(s) => Value::Name(s.clone()),
        Node::Attr(name, _) => row.expect("an attribute needs a row")[name.as_str()].clone(),
        Node::Agg(f, arg, _) => {
            let Some(arg) = arg else {
                return Value::Int(group.len() as i64);
            };
            let values: Vec<i64> = group.iter().map(|r| evaluate(arg, Some(*r), &[]).int()).collect();
            if values.is_empty() {
                return Value::Int(0);
            }
            let total: i64 = values.iter().sum();
            let n = values.len() as i64;
            Value::Int(match f.as_str() {
                "min" => *values.iter().min().unwrap(),
                "max" => *values.iter().max().unwrap(),
                "sum" => total,
                _ => {
                    let q = total / n;
                    if 2 * (total - q * n).abs() >= n { q + total.signum() } else { q }
                }
            })
        }
        Node::Minus(x, _) => Value::Int(-evaluate(x, row, group).int()),
        Node::Not(x, _) => flag(evaluate(x, row, group).int() == 0),
        Node::Bin(op, l, r, _) => {
            let (a, b) = (evaluate(l, row, group), evaluate(r, row, group));
            let (x, y) = (a.int(), b.int());
            match op.as_str() {
                "and" => flag(x != 0 && y != 0),
                "or" => flag(x != 0 || y != 0),
                "=" => flag(a == b),
                "!=" => flag(a != b),
                "<" => flag(a < b),
                "<=" => flag(a <= b),
                ">" => flag(a > b),
                ">=" => flag(a >= b),
                "+" => Value::Int(x + y),
                "-" => Value::Int(x - y),
                "*" => Value::Int(x * y),
                "/" => Value::Int(divide(x, y)),
                _ => Value::Int(if y == 0 { 0 } else { x % y }),
            }
        }
    }
}

fn answer(line: &str, tables: &Tables) -> Vec<String> {
    let parsed = tokenize(line).and_then(|toks| {
        let q = Parser { toks, pos: 0 }.query()?;
        let aggregated = check(&q)?;
        Ok((q, aggregated))
    });
    let (q, aggregated) = match parsed {
        Ok(x) => x,
        Err(QueryError(col, problem)) => return vec![format!("error at {col}: {problem}")],
    };
    let table = if q.table == "workouts" { &tables.workouts } else { &tables.lifts };
    let rows: Vec<&Row> = table
        .iter()
        .filter(|r| q.filter.as_ref().is_none_or(|(e, _)| evaluate(e, Some(*r), &[]).int() != 0))
        .collect();
    let units: Vec<(Option<&Row>, Vec<&Row>)> = if !aggregated {
        rows.iter().map(|&r| (Some(r), Vec::new())).collect()
    } else if q.group.is_empty() {
        vec![(None, rows)]
    } else {
        let mut groups: BTreeMap<Vec<Value>, Vec<&Row>> = BTreeMap::new();
        for r in rows {
            let id = q.group.iter().map(|(g, _)| r[g.as_str()].clone()).collect();
            groups.entry(id).or_default().push(r);
        }
        groups.into_values().map(|g| (Some(g[0]), g)).collect()
    };
    let mut result: Vec<(Vec<Value>, Vec<Value>)> = units
        .iter()
        .map(|(row, group)| {
            let values = q.items.iter().map(|e| evaluate(e, *row, group)).collect();
            let keys = q.order.iter().map(|(e, _)| evaluate(e, *row, group)).collect();
            (values, keys)
        })
        .collect();
    result.sort_by(|a, b| {
        for (i, (_, desc)) in q.order.iter().enumerate() {
            let c = a.1[i].cmp(&b.1[i]);
            if c.is_ne() {
                return if *desc { c.reverse() } else { c };
            }
        }
        std::cmp::Ordering::Equal
    });
    if let Some(n) = q.limit {
        result.truncate(n);
    }
    let mut out = vec![format!("rows {}", result.len())];
    for (values, _) in result {
        out.push(values.iter().map(|v| v.to_string()).collect::<Vec<_>>().join(" "));
    }
    out
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let lines: Vec<&str> = input.lines().collect();
    let first: Vec<&str> = lines[0].split_whitespace().collect();
    let mut index = Index::load(kvtape::connect());
    let mut client = liftlog::connect();
    let mut out = String::new();
    let token = match client.@@ll_login(«first[1], first[2]») {
        Ok(t) => t,
        Err(liftlog::Error::Denied(_)) => {
            println!("login denied");
            return;
        }
        Err(e) => fatal(e),
    };
    let mut s = Session { client, handle: first[1].to_string(), password: first[2].to_string(), token };
    let mut tables: Option<Tables> = None;
    for line in &lines[1..] {
        let words: Vec<&str> = line.split_whitespace().collect();
        let result = match words[0] {
            "track" => vec![index.track(&mut s, words[1])],
            "untrack" => vec![index.untrack(words[1])],
            "refresh" => index.refresh(&mut s),
            _ => answer(line, tables.get_or_insert_with(|| index.tables())),
        };
        if matches!(words[0], "track" | "untrack" | "refresh") {
            tables = None;
        }
        for l in result {
            out.push_str(&l);
            out.push('\n');
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
