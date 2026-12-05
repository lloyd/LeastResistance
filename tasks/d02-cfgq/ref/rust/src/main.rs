use std::collections::{BTreeMap, BTreeSet, HashMap};
use std::io::{self, Read, Write};

const WS: &[char] = &[' ', '\t'];

fn is_name(s: &str) -> bool {
    let mut bytes = s.bytes();
    matches!(bytes.next(), Some(b'a'..=b'z'))
        && bytes.all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_')
}

fn trim(s: &str) -> &str {
    s.trim_matches(WS)
}

#[derive(Clone, Debug, PartialEq)]
enum Part {
    Text(String),
    /// A ${...} reference; the section is None when it names a key of the
    /// section the value is expanded for.
    Ref(Option<String>, String),
}

#[derive(Clone, Debug)]
enum Kind {
    Int(i64),
    Bool(bool),
    Str(Vec<Part>),
    List(Vec<Value>),
}

#[derive(Clone, Debug)]
struct Value {
    kind: Kind,
}

impl Value {
    fn new(kind: Kind) -> Self {
        Value { kind }
    }

    fn type_name(&self) -> &'static str {
        match self.kind {
            Kind::Int(_) => "int",
            Kind::Bool(_) => "bool",
            Kind::Str(_) => "string",
            Kind::List(_) => "list",
        }
    }
}

fn parse_parts(text: &str, escapes: bool) -> Result<Vec<Part>, String> {
    let chars: Vec<char> = text.chars().collect();
    let mut parts = Vec::new();
    let mut buf = String::new();
    let mut i = 0;
    while i < chars.len() {
        let c = chars[i];
        if escapes && c == '\\' {
            let escaped = match chars.get(i + 1) {
                Some('"') => '"',
                Some('\\') => '\\',
                Some('$') => '$',
                Some('t') => '\t',
                _ => return Err("bad escape".into()),
            };
            buf.push(escaped);
            i += 2;
        } else if c == '$' && chars.get(i + 1) == Some(&'{') {
            let end = chars[i..].iter().position(|&c| c == '}').ok_or("bad reference")? + i;
            let inner: String = chars[i + 2..end].iter().collect();
            let part = if is_name(&inner) {
                Part::Ref(None, inner)
            } else {
                match inner.split_once('.') {
                    Some((s, k)) if is_name(s) && is_name(k) => Part::Ref(Some(s.into()), k.into()),
                    _ => return Err("bad reference".into()),
                }
            };
            if !buf.is_empty() {
                parts.push(Part::Text(std::mem::take(&mut buf)));
            }
            parts.push(part);
            i = end + 1;
        } else {
            buf.push(c);
            i += 1;
        }
    }
    if !buf.is_empty() {
        parts.push(Part::Text(buf));
    }
    Ok(parts)
}

/// The raw body of the quoted string starting at byte `start`, and the byte after it.
fn scan_quoted(text: &str, start: usize) -> Result<(&str, usize), String> {
    let bytes = text.as_bytes();
    let mut i = start + 1;
    while i < bytes.len() {
        match bytes[i] {
            b'\\' => i += 2,
            b'"' => return Ok((&text[start + 1..i], i + 1)),
            _ => i += 1,
        }
    }
    Err("unterminated string".into())
}

fn parse_scalar(text: &str) -> Result<Option<Value>, String> {
    match text {
        "true" => return Ok(Some(Value::new(Kind::Bool(true)))),
        "false" => return Ok(Some(Value::new(Kind::Bool(false)))),
        _ => {}
    }
    let digits = text.strip_prefix('-').unwrap_or(text);
    if digits.is_empty() || !digits.bytes().all(|b| b.is_ascii_digit()) {
        return Ok(None);
    }
    let n = text.parse::<i64>().map_err(|_| "integer out of range".to_string())?;
    Ok(Some(Value::new(Kind::Int(n))))
}

fn skip_ws(bytes: &[u8], mut i: usize) -> usize {
    while i < bytes.len() && (bytes[i] == b' ' || bytes[i] == b'\t') {
        i += 1;
    }
    i
}

fn parse_list(text: &str) -> Result<Value, String> {
    let bytes = text.as_bytes();
    let mut items = Vec::new();
    let mut i = 1;
    loop {
        i = skip_ws(bytes, i);
        if items.is_empty() && bytes.get(i) == Some(&b']') {
            i += 1;
            break;
        }
        if bytes.get(i) == Some(&b'"') {
            let (body, next) = scan_quoted(text, i)?;
            items.push(Value::new(Kind::Str(parse_parts(body, true)?)));
            i = next;
        } else {
            let end = bytes[i..].iter().position(|&b| b == b',' || b == b']').map_or(bytes.len(), |p| p + i);
            items.push(parse_scalar(trim(&text[i..end]))?.ok_or("bad list")?);
            i = end;
        }
        i = skip_ws(bytes, i);
        match bytes.get(i) {
            Some(b',') => i += 1,
            Some(b']') => {
                i += 1;
                break;
            }
            _ => return Err("bad list".into()),
        }
    }
    if !trim(&text[i..]).is_empty() {
        return Err("bad list".into());
    }
    Ok(Value::new(Kind::List(items)))
}

fn parse_value(text: &str) -> Result<Value, String> {
    if text.is_empty() {
        return Err("missing value".into());
    }
    if let Some(v) = parse_scalar(text)? {
        return Ok(v);
    }
    if text.starts_with('"') {
        let (body, end) = scan_quoted(text, 0)?;
        if !trim(&text[end..]).is_empty() {
            return Err("trailing text".into());
        }
        return Ok(Value::new(Kind::Str(parse_parts(body, true)?)));
    }
    if text.starts_with('[') {
        return parse_list(text);
    }
    Ok(Value::new(Kind::Str(parse_parts(text, false)?)))
}

#[derive(Default)]
struct Section {
    parents: Vec<String>,
    entries: BTreeMap<String, Value>,
}

#[derive(Default)]
struct Config {
    order: Vec<String>,
    sections: HashMap<String, Section>,
}

impl Config {
    fn header(&mut self, line: &str) -> Result<String, String> {
        let inner = line.strip_prefix('[').and_then(|l| l.strip_suffix(']')).ok_or("bad section header")?;
        let (name, parents) = match inner.split_once(':') {
            Some((name, list)) => (trim(name), list.split(',').map(trim).collect::<Vec<_>>()),
            None => (trim(inner), Vec::new()),
        };
        if !is_name(name) || !parents.iter().all(|p| is_name(p)) {
            return Err("bad section header".into());
        }
        if !parents.is_empty() && self.sections.contains_key(name) {
            return Err("parents redeclared".into());
        }
        for (i, p) in parents.iter().enumerate() {
            if parents[..i].contains(p) {
                return Err(format!("duplicate parent {}", p));
            }
            if !self.sections.contains_key(*p) {
                return Err(format!("unknown parent {}", p));
            }
        }
        if !self.sections.contains_key(name) {
            self.order.push(name.to_string());
            let parents = parents.iter().map(|p| p.to_string()).collect();
            self.sections.insert(name.to_string(), Section { parents, entries: BTreeMap::new() });
        }
        Ok(name.to_string())
    }

    fn entry(&mut self, current: Option<&str>, line: &str) -> Result<(), String> {
        let (key, rest) = line.split_once('=').ok_or("missing =")?;
        let key = trim(key);
        if !is_name(key) {
            return Err("bad key".into());
        }
        let current = current.ok_or("key outside section")?;
        let value = parse_value(trim(rest))?;
        if self.sections[current].entries.contains_key(key) {
            return Err(format!("duplicate key {}", key));
        }
        self.store(current, key, value);
        Ok(())
    }

    fn store(&mut self, section: &str, key: &str, value: Value) {
        if let Some(s) = self.sections.get_mut(section) {
            s.entries.insert(key.to_string(), value);
        }
    }

    fn parse(&mut self, lines: &[&str]) -> Result<(), String> {
        let mut current: Option<String> = None;
        for (n, raw) in lines.iter().enumerate() {
            let line = trim(raw);
            let result = if line.is_empty() || line.starts_with('#') || line.starts_with(';') {
                Ok(())
            } else if line.starts_with('[') {
                self.header(line).map(|name| current = Some(name))
            } else {
                self.entry(current.as_deref(), line)
            };
            result.map_err(|e| format!("line {}: {}", n + 1, e))?;
        }
        Ok(())
    }

    fn section(&self, name: &str) -> Result<&Section, String> {
        self.sections.get(name).ok_or_else(|| format!("no section {}", name))
    }

    /// The section, then each parent's lineage in turn, each section once.
    fn lineage<'a>(&'a self, section: &'a str) -> Vec<&'a str> {
        let mut order = Vec::new();
        self.visit(section, &mut order);
        order
    }

    fn visit<'a>(&'a self, section: &'a str, order: &mut Vec<&'a str>) {
        if order.contains(&section) {
            return;
        }
        order.push(section);
        for parent in &self.sections[section].parents {
            self.visit(parent, order);
        }
    }

    /// The section of the lineage that holds key.
    fn find<'a>(&'a self, section: &'a str, key: &str) -> Option<&'a str> {
        if !self.sections.contains_key(section) {
            return None;
        }
        self.lineage(section).into_iter().find(|s| self.sections[*s].entries.contains_key(key))
    }

    /// The value of key as seen from the named section.
    fn lookup(&self, section: &str, key: &str) -> Option<&Value> {
        let owner = self.find(section, key)?;
        self.sections[owner].entries.get(key)
    }

    fn keys(&self, section: &str) -> Vec<&str> {
        let all: BTreeSet<&str> = self
            .lineage(section)
            .into_iter()
            .flat_map(|s| self.sections[s].entries.keys().map(String::as_str))
            .collect();
        all.into_iter().collect()
    }

    fn value(&self, section: &str, key: &str) -> Result<&Value, String> {
        self.section(section)?;
        self.lookup(section, key).ok_or_else(|| format!("no key {}.{}", section, key))
    }
}

/// Expands references; `active` holds the (section, key) pairs being
/// expanded, so a reference back into one of them is a cycle. A bare
/// reference resolves in the section the value is expanded for, which for an
/// inherited value is not the one holding it.
struct Expander<'a> {
    config: &'a Config,
    active: Vec<(String, String)>,
}

impl<'a> Expander<'a> {
    fn new(config: &'a Config, section: &str, key: &str) -> Self {
        Expander { config, active: vec![(section.to_string(), key.to_string())] }
    }

    fn resolve(&mut self, section: Option<&str>, key: &str, context: &str) -> Result<String, String> {
        let sec = section.unwrap_or(context).to_string();
        let value = self
            .config
            .lookup(&sec, key)
            .ok_or_else(|| format!("undefined reference {}.{}", sec, key))?;
        let pair = (sec, key.to_string());
        if self.active.contains(&pair) {
            return Err(format!("reference cycle at {}.{}", pair.0, pair.1));
        }
        let sec = pair.0.clone();
        self.active.push(pair);
        let text = self.display(value, &sec, false);
        self.active.pop();
        text
    }

    fn display(&mut self, value: &Value, context: &str, quote: bool) -> Result<String, String> {
        match &value.kind {
            Kind::Int(n) => Ok(n.to_string()),
            Kind::Bool(b) => Ok(b.to_string()),
            Kind::Str(parts) => {
                let mut out = String::new();
                for part in parts {
                    match part {
                        Part::Text(t) => out.push_str(t),
                        Part::Ref(s, k) => out.push_str(&self.resolve(s.as_deref(), k, context)?),
                    }
                }
                Ok(if quote { format!("\"{}\"", out) } else { out })
            }
            Kind::List(items) => {
                let shown = items.iter().map(|v| self.display(v, context, true)).collect::<Result<Vec<_>, _>>()?;
                Ok(format!("[{}]", shown.join(", ")))
            }
        }
    }
}

fn expand(config: &Config, section: &str, key: &str, value: &Value) -> Result<String, String> {
    Expander::new(config, section, key).display(value, section, false)
}

fn split_path(path: &str) -> Result<(&str, &str), String> {
    match path.split_once('.') {
        Some((s, k)) if is_name(s) && is_name(k) => Ok((s, k)),
        _ => Err("bad query".into()),
    }
}

fn query(config: &mut Config, line: &str) -> Result<Vec<String>, String> {
    let words: Vec<&str> = line.split_whitespace().collect();
    let cmd = words[0];
    if cmd == "set" {
        let mut rest = trim(line)[3..].trim_start_matches(WS).splitn(2, WS);
        let (path, text) = match (rest.next(), rest.next()) {
            (Some(p), Some(t)) if !trim(t).is_empty() => (p, trim(t)),
            _ => return Err("bad query".into()),
        };
        let (s, k) = split_path(path)?;
        config.section(s)?;
        let value = parse_value(text)?;
        config.store(s, k, value);
        return Ok(vec!["ok".into()]);
    }
    let arity = match cmd {
        "sections" => 0,
        "keys" | "get" | "type" | "has" | "len" | "sum" | "dump" | "unset" | "origin" | "lineage" => 1,
        _ => return Err("bad query".into()),
    };
    if words.len() != arity + 1 {
        return Err("bad query".into());
    }
    match cmd {
        "sections" => {
            let names = config.order.join(" ");
            return Ok(vec![if names.is_empty() { "(none)".into() } else { names }]);
        }
        "keys" => {
            config.section(words[1])?;
            let keys = config.keys(words[1]).join(" ");
            return Ok(vec![if keys.is_empty() { "(none)".into() } else { keys }]);
        }
        "lineage" => {
            config.section(words[1])?;
            return Ok(vec![config.lineage(words[1]).join(" ")]);
        }
        "dump" => {
            let s = words[1];
            config.section(s)?;
            let mut out = vec![format!("[{}]", s)];
            for k in config.keys(s) {
                let value = config.lookup(s, k).expect("listed key");
                out.push(match expand(config, s, k, value) {
                    Ok(text) => format!("{} = {}", k, text),
                    Err(e) => format!("{} ! {}", k, e),
                });
            }
            return Ok(out);
        }
        _ => {}
    }
    let (s, k) = split_path(words[1])?;
    match cmd {
        "has" => {
            config.section(s)?;
            Ok(vec![config.lookup(s, k).is_some().to_string()])
        }
        "unset" => {
            let section = config.sections.get_mut(s).ok_or_else(|| format!("no section {}", s))?;
            section.entries.remove(k).ok_or_else(|| format!("no key {}.{}", s, k))?;
            Ok(vec!["ok".into()])
        }
        "get" => Ok(vec![expand(config, s, k, config.value(s, k)?)?]),
        "origin" => {
            config.value(s, k)?;
            Ok(vec![config.find(s, k).expect("found by value").to_string()])
        }
        "type" => Ok(vec![config.value(s, k)?.type_name().into()]),
        "len" => {
            let value = config.value(s, k)?;
            match &value.kind {
                Kind::List(items) => Ok(vec![items.len().to_string()]),
                Kind::Str(_) => Ok(vec![expand(config, s, k, value)?.chars().count().to_string()]),
                _ => Err("no length".into()),
            }
        }
        "sum" => match &config.value(s, k)?.kind {
            Kind::Int(n) => Ok(vec![n.to_string()]),
            Kind::List(items) => {
                let numbers = items
                    .iter()
                    .map(|v| match v.kind {
                        Kind::Int(n) => Some(n),
                        _ => None,
                    })
                    .collect::<Option<Vec<i64>>>()
                    .ok_or("not numeric")?;
                let total = numbers.iter().try_fold(0i64, |t, &n| t.checked_add(n)).ok_or("overflow")?;
                Ok(vec![total.to_string()])
            }
            _ => Err("not numeric".into()),
        },
        _ => unreachable!("arity table covers every command"),
    }
}

fn main() -> io::Result<()> {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input)?;
    let mut lines: Vec<&str> = input.split('\n').collect();
    if lines.last() == Some(&"") {
        lines.pop();
    }
    let split = lines.iter().position(|l| trim(l) == "%%").unwrap_or(lines.len());
    let out = io::stdout();
    let mut out = io::BufWriter::new(out.lock());
    let mut config = Config::default();
    if let Err(e) = config.parse(&lines[..split]) {
        writeln!(out, "error: {}", e)?;
        return out.flush();
    }
    for line in lines.iter().skip(split + 1) {
        if line.trim().is_empty() {
            continue;
        }
        match query(&mut config, line) {
            Ok(results) => {
                for r in results {
                    writeln!(out, "{}", r)?;
                }
            }
            Err(e) => writeln!(out, "error: {}", e)?,
        }
    }
    out.flush()
}
