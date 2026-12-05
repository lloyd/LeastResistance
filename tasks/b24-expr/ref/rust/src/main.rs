use std::io::{self, Read, Write};

/// Evaluates while parsing: post-order evaluation is the order in which the
/// recursive descent finishes each node. The first evaluation error is kept,
/// but parsing goes on because a later syntax error wins over it.
struct Calc<'a> {
    s: &'a str,
    i: usize,
    col: usize,
    tok: &'a str,
    err: Option<String>,
}

type Parsed = Result<i64, String>;

impl<'a> Calc<'a> {
    fn advance(&mut self) {
        let b = self.s.as_bytes();
        while self.i < b.len() && b[self.i] == b' ' {
            self.i += 1;
        }
        let mut j = (self.i + 1).min(b.len());
        if self.i < b.len() && b[self.i].is_ascii_digit() {
            while j < b.len() && b[j].is_ascii_digit() {
                j += 1;
            }
        }
        self.col = self.i + 1;
        self.tok = &self.s[self.i..j];
        self.i = j;
    }

    fn at(&self, ops: &str) -> bool {
        self.tok.len() == 1 && ops.contains(self.tok)
    }

    fn unexpected<T>(&self) -> Result<T, String> {
        let what = if self.tok.is_empty() { "end of input".to_string() } else { format!("'{}'", self.tok) };
        Err(format!("error at {}: unexpected {what}", self.col))
    }

    fn fit(&mut self, v: Option<i64>, col: usize) -> i64 {
        v.unwrap_or_else(|| self.bad(col, "overflow"))
    }

    fn bad(&mut self, col: usize, msg: &str) -> i64 {
        self.err.get_or_insert_with(|| format!("error at {col}: {msg}"));
        0
    }

    fn expr(&mut self) -> Parsed {
        let mut a = self.term()?;
        while self.at("+-") {
            let (op, col) = (self.tok, self.col);
            self.advance();
            let b = self.term()?;
            a = self.fit(if op == "+" { a.checked_add(b) } else { a.checked_sub(b) }, col);
        }
        Ok(a)
    }

    fn term(&mut self) -> Parsed {
        let mut a = self.unary()?;
        while self.at("*/%") {
            let (op, col) = (self.tok, self.col);
            self.advance();
            let b = self.unary()?;
            a = match op {
                "*" => self.fit(a.checked_mul(b), col),
                _ if b == 0 => self.bad(col, "division by zero"),
                "/" => self.fit(a.checked_div(b), col),
                _ => a.wrapping_rem(b),
            };
        }
        Ok(a)
    }

    fn unary(&mut self) -> Parsed {
        if self.at("-") {
            let col = self.col;
            self.advance();
            let a = self.unary()?;
            return Ok(self.fit(a.checked_neg(), col));
        }
        let a = self.primary()?;
        if !self.at("^") {
            return Ok(a);
        }
        let col = self.col;
        self.advance();
        let mut b = self.unary()?;
        if b < 0 {
            return Ok(self.bad(col, "negative exponent"));
        }
        if b >= 64 {
            if !(-1..=1).contains(&a) {
                return Ok(self.bad(col, "overflow"));
            }
            b = 62 + b % 2;
        }
        Ok(self.fit(a.checked_pow(b as u32), col))
    }

    fn primary(&mut self) -> Parsed {
        if self.tok.starts_with(|c: char| c.is_ascii_digit()) {
            let v = self.tok.parse().map_err(|_| format!("error at {}: number too large", self.col))?;
            self.advance();
            return Ok(v);
        }
        if !self.at("(") {
            return self.unexpected();
        }
        self.advance();
        let v = self.expr()?;
        if !self.at(")") {
            return self.unexpected();
        }
        self.advance();
        Ok(v)
    }
}

fn evaluate(s: &str) -> String {
    let mut c = Calc { s, i: 0, col: 0, tok: "", err: None };
    c.advance();
    let r = c.expr().and_then(|v| if c.tok.is_empty() { Ok(v) } else { c.unexpected() });
    match (r, c.err) {
        (Err(e), _) | (Ok(_), Some(e)) => e,
        (Ok(v), None) => v.to_string(),
    }
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let mut lines = s.split('\n');
    let n: usize = lines.next().unwrap().trim().parse().unwrap();
    let out: String = lines.take(n).map(|l| evaluate(l) + "\n").collect();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
