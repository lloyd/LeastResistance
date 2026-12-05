mod liftlog;

use liftlog::{Client, Error};
use std::fmt::Write as _;
use std::io::{self, Read, Write};

fn rank(role: &str) -> u8 {
    match role {
        "owner" => 0,
        "admin" => 1,
        _ => 2,
    }
}

fn roster(client: &mut Client, token: &str, name: &str, out: &mut String) -> Result<(), Error> {
    let club = match client.@@ll_club_find(«token, name») {
        Ok(club) => club,
        Err(Error::NotFound(_) | Error::Invalid(_)) => {
            writeln!(out, "{name}: no such club").unwrap();
            return Ok(());
        }
        Err(e) => return Err(e),
    };
    let mut rows = Vec::new();
    let mut cursor = String::new();
    loop {
        let (members, next) = client.@@ll_club_members(«token, club.id, &cursor, 50»)?;
        let ids: Vec<i64> = members.iter().map(|m| m.athlete).collect();
        let athletes = client.@@ll_athletes_get_many(«token, &ids»)?;
        for m in members {
            let handle = athletes.iter().find(|a| a.id == m.athlete).map(|a| a.handle.clone()).unwrap_or_default();
            rows.push((rank(&m.role), handle, m.role, m.since));
        }
        if next.is_empty() {
            break;
        }
        cursor = next;
    }
    rows.sort();
    writeln!(out, "{name}: {}", rows.len()).unwrap();
    for (_, handle, role, since) in rows {
        writeln!(out, "{role} {handle} {since}").unwrap();
    }
    Ok(())
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut lines = input.lines().filter(|l| !l.trim().is_empty());
    let head: Vec<&str> = lines.next().unwrap().split_whitespace().collect();
    let mut client = liftlog::connect();
    let mut out = String::new();
    match client.@@ll_login(«head[1], head[2]») {
        Ok(token) => {
            for line in lines {
                let f: Vec<&str> = line.split_whitespace().collect();
                if f.len() == 2 && f[0] == "club" {
                    roster(&mut client, &token, f[1], &mut out).unwrap();
                }
            }
        }
        Err(Error::Denied(_)) => out.push_str("login denied\n"),
        Err(e) => panic!("{e}"),
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
