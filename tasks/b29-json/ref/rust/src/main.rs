use std::collections::BTreeMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

struct Fail(usize, &'static str);

type Parsed<T> = Result<(T, usize), Fail>;

struct Parser {
    s: Vec<u8>,
}

impl Parser {
    fn at(&self, i: usize, c: u8) -> bool {
        self.s.get(i) == Some(&c)
    }

    fn is_digit(&self, i: usize) -> bool {
        self.s.get(i).is_some_and(u8::is_ascii_digit)
    }

    fn unexpected(&self, i: usize) -> Fail {
        Fail(i, if i >= self.s.len() { "unexpected end of input" } else { "unexpected character" })
    }

    fn skip_ws(&self, mut i: usize) -> usize {
        while self.s.get(i).is_some_and(|c| b" \t\n\r".contains(c)) {
            i += 1;
        }
        i
    }

    /// The code unit of a well-formed \u escape at i.
    fn hex4(&self, i: usize) -> Option<u32> {
        let h = self.s.get(i..i + 6)?.strip_prefix(b"\\u")?;
        if !h.iter().all(u8::is_ascii_hexdigit) {
            return None;
        }
        u32::from_str_radix(std::str::from_utf8(h).ok()?, 16).ok()
    }

    fn string(&self, mut i: usize) -> Parsed<String> {
        let mut out = String::new();
        i += 1;
        loop {
            let j = i + self.s[i..].iter().position(|&c| c == b'"' || c == b'\\' || c < 0x20).unwrap_or(self.s.len() - i);
            out.push_str(std::str::from_utf8(&self.s[i..j]).unwrap());
            i = j;
            match self.s.get(i) {
                None => return Err(self.unexpected(i)),
                Some(b'"') => return Ok((out, i + 1)),
                Some(&c) if c < 0x20 => return Err(Fail(i, "control character in string")),
                _ => {}
            }
            let simple = match self.s.get(i + 1) {
                Some(b'"') => '"',
                Some(b'\\') => '\\',
                Some(b'/') => '/',
                Some(b'b') => '\u{8}',
                Some(b'f') => '\u{c}',
                Some(b'n') => '\n',
                Some(b'r') => '\r',
                Some(b't') => '\t',
                _ => '\0',
            };
            if simple != '\0' {
                out.push(simple);
                i += 2;
                continue;
            }
            let mut u = self.hex4(i).ok_or(Fail(i, "invalid escape"))?;
            if (0xd800..=0xdfff).contains(&u) {
                match self.hex4(i + 6) {
                    Some(lo) if u < 0xdc00 && (0xdc00..=0xdfff).contains(&lo) => {
                        u = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
                        i += 6;
                    }
                    _ => return Err(Fail(i, "invalid surrogate")),
                }
            }
            out.push(char::from_u32(u).unwrap());
            i += 6;
        }
    }

    fn digits(&self, i: usize) -> Result<usize, Fail> {
        let mut j = i;
        while self.is_digit(j) {
            j += 1;
        }
        if j == i { Err(self.unexpected(i)) } else { Ok(j) }
    }

    fn number(&self, start: usize) -> Parsed<String> {
        let neg = self.at(start, b'-');
        let mut i = start + usize::from(neg);
        let int_start = i;
        i = if self.at(i, b'0') { i + 1 } else { self.digits(i)? };
        let mut mantissa = self.s[int_start..i].to_vec();
        let mut exp: i64 = 0;
        if self.at(i, b'.') {
            let j = self.digits(i + 1)?;
            mantissa.extend_from_slice(&self.s[i + 1..j]);
            exp -= (j - i - 1) as i64;
            i = j;
        }
        if self.at(i, b'e') || self.at(i, b'E') {
            let j = i + 1 + usize::from(self.at(i + 1, b'+') || self.at(i + 1, b'-'));
            let k = self.digits(j)?;
            exp += std::str::from_utf8(&self.s[i + 1..k]).unwrap().trim_start_matches('+').parse::<i64>().unwrap();
            i = k;
        }
        // The value is mantissa * 10^exp; compare it as a decimal string.
        let mantissa = String::from_utf8(mantissa).unwrap();
        let sig = mantissa.trim_start_matches('0');
        if sig.is_empty() {
            return Ok(("0".to_string(), i));
        }
        let trimmed = sig.trim_end_matches('0');
        exp += (sig.len() - trimmed.len()) as i64;
        if exp < 0 {
            return Err(Fail(start, "number is not an integer"));
        }
        let limit = if neg { "9223372036854775808" } else { "9223372036854775807" };
        if trimmed.len() as i64 + exp > 19 {
            return Err(Fail(start, "number out of range"));
        }
        let text = trimmed.to_string() + &"0".repeat(exp as usize);
        if text.len() == 19 && text.as_str() > limit {
            return Err(Fail(start, "number out of range"));
        }
        Ok((if neg { format!("-{text}") } else { text }, i))
    }

    fn value(&self, i: usize) -> Parsed<String> {
        let mut i = self.skip_ws(i);
        match self.s.get(i) {
            Some(b'{') => {
                let mut members = BTreeMap::new();
                i = self.skip_ws(i + 1);
                if self.at(i, b'}') {
                    return Ok(("{}".to_string(), i + 1));
                }
                loop {
                    i = self.skip_ws(i);
                    if !self.at(i, b'"') {
                        return Err(self.unexpected(i));
                    }
                    let (key, j) = self.string(i)?;
                    if members.contains_key(&key) {
                        return Err(Fail(i, "duplicate key"));
                    }
                    i = self.skip_ws(j);
                    if !self.at(i, b':') {
                        return Err(self.unexpected(i));
                    }
                    let (v, j) = self.value(i + 1)?;
                    members.insert(key, v);
                    i = self.skip_ws(j);
                    if self.at(i, b'}') {
                        let parts: Vec<String> = members.iter().map(|(k, v)| quote(k) + ":" + v).collect();
                        return Ok((format!("{{{}}}", parts.join(",")), i + 1));
                    }
                    if !self.at(i, b',') {
                        return Err(self.unexpected(i));
                    }
                    i += 1;
                }
            }
            Some(b'[') => {
                let mut items = Vec::new();
                i = self.skip_ws(i + 1);
                if self.at(i, b']') {
                    return Ok(("[]".to_string(), i + 1));
                }
                loop {
                    let (v, j) = self.value(i)?;
                    items.push(v);
                    i = self.skip_ws(j);
                    if self.at(i, b']') {
                        return Ok((format!("[{}]", items.join(",")), i + 1));
                    }
                    if !self.at(i, b',') {
                        return Err(self.unexpected(i));
                    }
                    i += 1;
                }
            }
            Some(b'"') => self.string(i).map(|(s, j)| (quote(&s), j)),
            Some(b'-' | b'0'..=b'9') => self.number(i),
            Some(&c) => {
                let word = ["true", "false", "null"].into_iter().find(|w| w.as_bytes()[0] == c).ok_or(self.unexpected(i))?;
                for (k, &b) in word.as_bytes().iter().enumerate() {
                    if !self.at(i + k, b) {
                        return Err(self.unexpected(i + k));
                    }
                }
                Ok((word.to_string(), i + word.len()))
            }
            None => Err(self.unexpected(i)),
        }
    }
}

fn quote(s: &str) -> String {
    let mut out = String::from("\"");
    for ch in s.chars() {
        match ch {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\u{8}' => out.push_str("\\b"),
            '\u{c}' => out.push_str("\\f"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            ' '..='~' => out.push(ch),
            _ => {
                let mut units = [0u16; 2];
                for u in ch.encode_utf16(&mut units) {
                    write!(out, "\\u{u:04x}").unwrap();
                }
            }
        }
    }
    out.push('"');
    out
}

fn main() {
    let mut s = Vec::new();
    io::stdin().read_to_end(&mut s).unwrap();
    let p = Parser { s };
    let result = p.value(0).and_then(|(out, end)| {
        let end = p.skip_ws(end);
        if end < p.s.len() { Err(p.unexpected(end)) } else { Ok(out) }
    });
    let line = match result {
        Ok(out) => out,
        Err(Fail(at, msg)) => format!("error at offset {at}: {msg}"),
    };
    io::stdout().write_all((line + "\n").as_bytes()).unwrap();
}
