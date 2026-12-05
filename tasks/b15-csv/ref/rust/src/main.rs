use std::io::{self, Read, Write};

struct Fail(usize, String);

fn encode(f: &[u8], alone: bool, out: &mut Vec<u8>) {
    if (alone && f.is_empty()) || f.iter().any(|c| b",\"\r\n".contains(c)) {
        out.push(b'"');
        for &c in f {
            out.extend_from_slice(if c == b'"' { b"\"\"" } else { std::slice::from_ref(&c) });
        }
        out.push(b'"');
    } else {
        out.extend_from_slice(f);
    }
}

fn parse(s: &[u8]) -> Result<Vec<u8>, Fail> {
    let mut out = Vec::new();
    let (mut i, mut width) = (0, None);
    while i < s.len() {
        let start = i;
        let mut fields: Vec<Vec<u8>> = Vec::new();
        loop {
            let mut field = Vec::new();
            if s[i] == b'"' {
                let q = i;
                i += 1;
                loop {
                    let j = s[i..].iter().position(|&c| c == b'"').ok_or(Fail(q, "unterminated quoted field".into()))?;
                    field.extend_from_slice(&s[i..i + j]);
                    i += j + 1;
                    if s.get(i) != Some(&b'"') {
                        break;
                    }
                    field.push(b'"');
                    i += 1;
                }
                let rest = &s[i..];
                if !(rest.starts_with(b",") || rest.starts_with(b"\n") || rest.starts_with(b"\r\n")) {
                    return Err(Fail(i, "expected comma or line break after closing quote".into()));
                }
            } else {
                let j = i + s[i..].iter().position(|c| b",\n\r\"".contains(c)).unwrap();
                if s[j] == b'"' {
                    return Err(Fail(j, "quote in unquoted field".into()));
                }
                if s[j] == b'\r' && s.get(j + 1) != Some(&b'\n') {
                    return Err(Fail(j, "bare CR".into()));
                }
                field.extend_from_slice(&s[i..j]);
                i = j;
            }
            fields.push(field);
            i += 1;
            if s[i - 1] != b',' {
                i += usize::from(s[i - 1] == b'\r');
                break;
            }
        }
        let w = *width.get_or_insert(fields.len());
        if fields.len() != w {
            return Err(Fail(start, format!("expected {w} fields, found {}", fields.len())));
        }
        for (k, f) in fields.iter().enumerate() {
            if k > 0 {
                out.push(b',');
            }
            encode(f, fields.len() == 1, &mut out);
        }
        out.push(b'\n');
    }
    Ok(out)
}

fn main() {
    let mut s = Vec::new();
    io::stdin().read_to_end(&mut s).unwrap();
    let out = parse(&s).unwrap_or_else(|Fail(at, msg)| {
        let line = s[..at].iter().filter(|&&c| c == b'\n').count() + 1;
        let col = at - s[..at].iter().rposition(|&c| c == b'\n').map_or(0, |p| p + 1) + 1;
        format!("error at line {line}, column {col}: {msg}\n").into_bytes()
    });
    io::stdout().write_all(&out).unwrap();
}
