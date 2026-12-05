mod docweave;

use docweave::{Client, Error};
use std::io::{self, Read, Write};

enum Fail {
    NoMatch,
    Lib(Error),
}

impl From<Error> for Fail {
    fn from(e: Error) -> Fail {
        Fail::Lib(e)
    }
}

fn select(client: &mut Client, doc: &str, sel: &str) -> Result<i64, Fail> {
    if sel == "root" {
        return Ok(client.@@dw_root(«doc»)?);
    }
    let (key, value) = sel.split_once('=').unwrap_or((sel, ""));
    client.@@dw_find(«doc, key, value»)?.first().copied().ok_or(Fail::NoMatch)
}

fn run(client: &mut Client, doc: &str, line: &str) -> Result<Vec<String>, Fail> {
    let f: Vec<&str> = line.split(' ').collect();
    let node = select(client, doc, f[1])?;
    let rest = line.splitn(3, ' ').nth(2).unwrap_or("");
    let one = |s: String| Ok(vec![s]);
    match f[0] {
        "show" => {
            let text = client.@@dw_render(«doc, node»)?;
            if text.is_empty() {
                return one("(empty)".into());
            }
            Ok(text.lines().map(String::from).collect())
        }
        "path" => {
            let mut kinds = Vec::new();
            let mut cur = node;
            while cur != 0 {
                kinds.push(client.@@dw_kind(«doc, cur»)?);
                cur = client.@@dw_parent(«doc, cur»)?;
            }
            kinds.reverse();
            one(kinds.join("/"))
        }
        "attrs" => {
            let pairs = client.@@dw_attrs(«doc, node»)?;
            if pairs.is_empty() {
                return one("(none)".into());
            }
            one(pairs.iter().map(|(k, v)| format!("{k}={v}")).collect::<Vec<_>>().join(" "))
        }
        "set" => {
            let (key, value) = f[2].split_once('=').unwrap_or((f[2], ""));
            client.@@dw_set_attr(«doc, node, key, value»)?;
            one("ok".into())
        }
        "unset" => {
            client.@@dw_del_attr(«doc, node, f[2]»)?;
            one("ok".into())
        }
        "text" => {
            client.@@dw_set_text(«doc, node, rest»)?;
            one("ok".into())
        }
        "add" => one(client.@@dw_insert_para(«doc, node, -1, rest»)?.to_string()),
        "drop" => one(format!("dropped {}", client.@@dw_delete(«doc, node»)?)),
        "move" => {
            let target = select(client, doc, f[2])?;
            client.@@dw_move(«doc, node, target, f[3].parse().unwrap()»)?;
            one("ok".into())
        }
        _ => {
            let style = f[2];
            let mut n = 0;
            for kid in client.@@dw_children(«doc, node»)? {
                if client.@@dw_kind(«doc, kid»)? == "span" && client.@@dw_style_of(«doc, kid»)? != style {
                    client.@@dw_restyle(«doc, kid, style»)?;
                    n += 1;
                }
            }
            one(format!("restyled {n}"))
        }
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines();
    let doc = lines.next().unwrap().split(' ').nth(1).unwrap().to_string();
    let mut client = docweave::connect();
    let mut out = String::new();
    for line in lines {
        let result = match run(&mut client, &doc, line) {
            Ok(v) => v,
            Err(Fail::NoMatch) => vec!["no match".to_string()],
            Err(Fail::Lib(e)) => vec![
                match e {
                    Error::Invalid(_) => "invalid",
                    Error::NotFound(_) => "not_found",
                    Error::Conflict(_) => "conflict",
                    Error::Nesting(_) => "nesting",
                    Error::Broken(_) => "broken",
                    Error::Busy(_) => "busy",
                }
                .to_string(),
            ],
        };
        for l in result {
            out.push_str(&l);
            out.push('\n');
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
