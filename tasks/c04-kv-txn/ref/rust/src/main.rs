mod kvtape;

use std::io::{self, Read, Write};

enum Fail {
    Lib(kvtape::Error),
    Mismatch,
    Aborted,
}

impl From<kvtape::Error> for Fail {
    fn from(e: kvtape::Error) -> Self {
        Fail::Lib(e)
    }
}

impl Fail {
    fn kind(&self) -> &'static str {
        match self {
            Fail::Lib(kvtape::Error::Invalid(_)) => "invalid",
            Fail::Lib(kvtape::Error::NotFound(_)) => "not_found",
            Fail::Lib(kvtape::Error::Conflict(_)) => "conflict",
            Fail::Mismatch => "mismatch",
            Fail::Aborted => "aborted",
        }
    }
}

struct Group<'a> {
    client: &'a mut kvtape::Client,
    marks: Vec<(String, i64)>,
    written: usize,
}

impl Group<'_> {
    fn mark(&mut self, tapes: &[&str]) -> Result<(), Fail> {
        for &t in tapes {
            if !self.marks.iter().any(|(m, _)| m == t) {
                let at = self.client.@@mark(«t»)?;
                self.marks.push((t.to_string(), at));
            }
        }
        Ok(())
    }

    fn apply(&mut self, f: &[&str]) -> Result<(), Fail> {
        match f[0] {
            "set" => {
                self.mark(&[f[1]])?;
                self.client.@@put(«f[1], f[2], f[3].parse().unwrap()»)?;
                self.written += 1;
            }
            "del" => {
                self.mark(&[f[1]])?;
                self.client.@@remove(«f[1], f[2]»)?;
                self.written += 1;
            }
            "add" => {
                self.mark(&[f[1]])?;
                let delta: i64 = f[3].parse().unwrap();
                let value = self.client.@@get(«f[1], f[2]»)? + delta;
                self.client.@@put(«f[1], f[2], value»)?;
                self.written += 1;
            }
            "move" => {
                let (src, dst, key) = (f[1], f[2], f[3]);
                self.mark(&[src, dst])?;
                let value = self.client.@@get(«src, key»)?;
                self.client.@@put(«dst, key, value»)?;
                self.written += 1;
                self.client.@@remove(«src, key»)?;
                self.written += 1;
            }
            "expect" => {
                let want: i64 = f[3].parse().unwrap();
                if self.client.@@get(«f[1], f[2]»)? != want {
                    return Err(Fail::Mismatch);
                }
            }
            "abort" => return Err(Fail::Aborted),
            _ => {}
        }
        Ok(())
    }
}

fn run_group(client: &mut kvtape::Client, ops: &[Vec<&str>]) -> String {
    let mut g = Group { client, marks: Vec::new(), written: 0 };
    for (n, f) in ops.iter().enumerate() {
        if let Err(e) = g.apply(f) {
            for (t, m) in &g.marks {
                g.client.@@rewind(«t, *m»).unwrap();
            }
            return format!("failed {} {} undone {}", n + 1, e.kind(), g.written);
        }
    }
    format!("ok {}", g.written)
}

fn top(client: &mut kvtape::Client, cmd: &str, tape: &str) -> String {
    let result = if cmd == "check" {
        client
            .@@records(«tape»)
            .and_then(|r| client.@@size(«tape»).map(|l| format!("{tape} records {r} live {l}")))
    } else {
        client.@@compact(«tape»).map(|d| format!("{tape} dropped {d}"))
    };
    match result {
        Ok(text) => text,
        Err(kvtape::Error::NotFound(_)) => format!("{tape} missing"),
        Err(kvtape::Error::Invalid(_)) => format!("{tape} invalid"),
        Err(e) => panic!("{e}"),
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = kvtape::connect();
    let mut out = String::new();
    let mut group: Option<(&str, Vec<Vec<&str>>)> = None;
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        if f.is_empty() {
            continue;
        }
        match group.as_mut() {
            Some((label, _)) if f[0] == "end" => {
                let label = *label;
                let (_, ops) = group.take().unwrap();
                out += &format!("{label} {}\n", run_group(&mut client, &ops));
            }
            Some((_, ops)) => ops.push(f),
            None if f[0] == "begin" => group = Some((f[1], Vec::new())),
            None => out += &(top(&mut client, f[0], f[1]) + "\n"),
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
