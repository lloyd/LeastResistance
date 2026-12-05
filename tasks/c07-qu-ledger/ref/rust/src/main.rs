mod quant;

use quant::Error;
use std::io::{self, Read, Write};

fn kind(e: &Error) -> &'static str {
    match e {
        Error::Invalid(_) => "invalid",
        Error::NotFound(_) => "not_found",
        Error::Conflict(_) => "conflict",
        Error::Denied(_) => "denied",
        Error::Busy(_) => "busy",
        Error::Mismatch(_) => "mismatch",
        Error::Inexact(_) => "inexact",
        Error::Insufficient(_) => "insufficient",
        Error::Overflow(_) => "overflow",
        Error::Full(_) => "full",
    }
}

fn fmt(q: &quant::Quantity) -> String {
    format!("{} {}", q.amount, q.unit)
}

fn total(client: &mut quant::Client, unit: &str) -> Result<String, Error> {
    let mut acc = client.@@qu_make(«0, unit»)?;
    let (mut n, mut after) = (0, String::new());
    loop {
        let page = client.@@qu_registers(«"", &after, 100»)?;
        for reg in &page {
            let q = client.@@qu_load(«reg»)?;
            let v = match client.@@qu_convert(«&q, unit, "nearest"») {
                Ok(v) => v,
                Err(Error::Mismatch(_)) => continue,
                Err(e) => return Err(e),
            };
            acc = client.@@qu_add(«&acc, &v»)?;
            n += 1;
        }
        match page.last() {
            Some(last) if page.len() == 100 => after = last.clone(),
            _ => break,
        }
    }
    Ok(format!("total {} over {n} registers", fmt(&acc)))
}

fn run(client: &mut quant::Client, f: &[&str]) -> Result<String, Error> {
    let int = |s: &str| s.parse::<i64>().unwrap();
    let a = f[1];
    match f[0] {
        "set" | "add" | "sub" => {
            let q = client.@@qu_parse(«&format!("{} {}", f[2], f[3])»)?;
            let r = match f[0] {
                "set" => client.@@qu_store(«a, &q»).map(|()| q),
                "sub" => client.@@qu_withdraw(«a, &q»),
                _ => match client.@@qu_deposit(«a, &q») {
                    Err(Error::NotFound(_)) => client.@@qu_store(«a, &q»).map(|()| q),
                    r => r,
                },
            }?;
            Ok(format!("{a} = {}", fmt(&r)))
        }
        "in" => Ok(format!("{a} = {}", fmt(&client.@@qu_rebase(«a, f[2], f[3]»)?))),
        "scale" => {
            let q = client.@@qu_load(«a»)?;
            let q = client.@@qu_scale(«&q, int(f[2]), int(f[3]), f[4]»)?;
            client.@@qu_store(«a, &q»)?;
            Ok(format!("{a} = {}", fmt(&q)))
        }
        "drop" => client.@@qu_clear(«a»).map(|()| format!("{a} dropped")),
        "seal" => client.@@qu_seal(«a»).map(|()| format!("{a} sealed")),
        "unseal" => client.@@qu_unseal(«a»).map(|()| format!("{a} unsealed")),
        "unit" => {
            client.@@qu_define_unit(«a, f[4], int(f[2]), int(f[3])»)?;
            let (num, den) = client.@@qu_factor(«a»)?;
            let dim = client.@@qu_dimension_of(«a»)?;
            let base = client.@@qu_base_unit(«&dim»)?;
            Ok(format!("{a} = {num}/{den} {base}"))
        }
        "dim" => client.@@qu_define_dimension(«a, f[2]»).map(|()| format!("{a} base {}", f[2])),
        "forget" => client.@@qu_remove_unit(«a»).map(|()| format!("{a} forgotten")),
        _ => total(client, a),
    }
}

fn dims(client: &mut quant::Client) -> Result<String, Error> {
    let mut lines = Vec::new();
    for d in client.@@qu_dimensions()? {
        let base = client.@@qu_base_unit(«&d»)?;
        let n = client.@@qu_units(«&d»)?.len();
        lines.push(format!("{d} {base} {n}"));
    }
    Ok(lines.join("\n"))
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = quant::connect();
    let mut out = String::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split(' ').collect();
        let r = if f[0] == "dims" { dims(&mut client) } else { run(&mut client, &f) };
        match r {
            Ok(text) => out.push_str(&text),
            Err(e) => out.push_str(kind(&e)),
        }
        out.push('\n');
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
