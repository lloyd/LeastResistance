mod liftlog;

use liftlog::{Client, Club, Error};
use std::collections::{BTreeMap, HashMap, HashSet};
use std::io::{self, Read, Write};

/// Runs club commands as whoever logged in last.
struct Script {
    client: Client,
    token: Option<String>,
    me: i64,
    ids: HashMap<String, i64>,
}

/// Which failure kind of a call maps to which message.
type Replies<'a> = &'a [(fn(&Error) -> bool, String)];

/// The message for how a call ended: done on success, else the one its failure maps to.
fn outcome(r: Result<(), Error>, done: String, replies: Replies) -> Result<String, Error> {
    match r {
        Ok(()) => Ok(done),
        Err(e) => replies.iter().find(|(is, _)| is(&e)).map(|(_, msg)| msg.clone()).ok_or(e),
    }
}

fn not_found(e: &Error) -> bool {
    matches!(e, Error::NotFound(_))
}

fn denied(e: &Error) -> bool {
    matches!(e, Error::Denied(_))
}

fn conflict(e: &Error) -> bool {
    matches!(e, Error::Conflict(_))
}

impl Script {
    fn login(&mut self, handle: &str, password: &str) -> Result<Vec<String>, Error> {
        match self.client.@@ll_login(«handle, password») {
            Ok(token) => {
                self.me = self.client.@@ll_whoami(«&token»)?;
                self.token = Some(token);
                Ok(Vec::new())
            }
            Err(Error::Denied(_)) => {
                self.token = None;
                Ok(vec![format!("{handle}: login denied")])
            }
            Err(e) => Err(e),
        }
    }

    /// The athlete's id, or 0 if no athlete has the handle.
    fn athlete(&mut self, token: &str, handle: &str) -> Result<i64, Error> {
        if let Some(&id) = self.ids.get(handle) {
            return Ok(id);
        }
        let id = match self.client.@@ll_athlete_find(«token, handle») {
            Ok(a) => a.id,
            Err(Error::NotFound(_) | Error::Invalid(_)) => 0,
            Err(e) => return Err(e),
        };
        self.ids.insert(handle.to_string(), id);
        Ok(id)
    }

    fn run(&mut self, cmd: &str, name: &str, args: &[&str]) -> Result<Vec<String>, Error> {
        let Some(token) = self.token.clone() else {
            return Ok(vec![format!("{name}: no session")]);
        };
        let club = match self.client.@@ll_club_find(«&token, name») {
            Ok(c) => c,
            Err(Error::NotFound(_) | Error::Invalid(_)) => return Ok(vec![format!("{name}: no such club")]),
            Err(e) => return Err(e),
        };
        let lines = match cmd {
            "invite" => self.invite(&token, &club, args)?,
            "staff" => self.staff(&token, &club, args)?,
            _ => vec![self.single(&token, cmd, &club, args)?],
        };
        Ok(lines.into_iter().map(|x| format!("{name}: {x}")).collect())
    }

    fn single(&mut self, token: &str, cmd: &str, club: &Club, args: &[&str]) -> Result<String, Error> {
        let c = &mut self.client;
        match cmd {
            "join" => {
                let r = c.@@ll_club_join(«token, club.id»);
                return outcome(r, "joined".into(), &[(denied, "not invited".into()), (conflict, "already a member".into())]);
            }
            "leave" => {
                let r = c.@@ll_club_leave(«token, club.id»);
                return outcome(r, "left".into(), &[(not_found, "not a member".into()), (conflict, "owner cannot leave".into())]);
            }
            _ => {}
        }
        let who = args[0];
        let a = self.athlete(token, who)?;
        if a == 0 {
            return Ok(format!("{who} unknown"));
        }
        let c = &mut self.client;
        if cmd == "kick" {
            let r = c.@@ll_club_kick(«token, club.id, a»);
            return outcome(
                r,
                format!("removed {who}"),
                &[(not_found, format!("{who} not a member")), (denied, format!("may not remove {who}")), (conflict, format!("{who} is the owner"))],
            );
        }
        let r = c.@@ll_club_transfer(«token, club.id, a»);
        outcome(
            r,
            format!("handed to {who}"),
            &[(not_found, format!("{who} not a member")), (denied, "not the owner".into()), (conflict, "already yours".into())],
        )
    }

    fn invite(&mut self, token: &str, club: &Club, handles: &[&str]) -> Result<Vec<String>, Error> {
        let me = self.me;
        let role = match self.client.@@ll_club_role(«token, club.id, me») {
            Ok(r) => r,
            Err(Error::NotFound(_)) => String::new(),
            Err(e) => return Err(e),
        };
        if role != "owner" && role != "admin" {
            return Ok(vec!["not an admin".into()]);
        }
        let mut out = Vec::new();
        for &who in handles {
            let a = self.athlete(token, who)?;
            if a == 0 {
                out.push(format!("{who} unknown"));
                continue;
            }
            let r = self.client.@@ll_club_invite(«token, club.id, a»);
            out.push(outcome(r, format!("invited {who}"), &[(conflict, format!("{who} already in"))])?);
        }
        Ok(out)
    }

    fn staff(&mut self, token: &str, club: &Club, handles: &[&str]) -> Result<Vec<String>, Error> {
        if club.owner != self.me {
            return Ok(vec!["not the owner".into()]);
        }
        let mut roles = BTreeMap::new();
        let mut cursor = String::new();
        loop {
            let (page, next) = self.client.@@ll_club_members(«token, club.id, &cursor, 50»)?;
            roles.extend(page.into_iter().map(|m| (m.athlete, m.role)));
            if next.is_empty() {
                break;
            }
            cursor = next;
        }
        let mut out = Vec::new();
        let mut wanted = HashSet::new();
        for &who in handles {
            let a = self.athlete(token, who)?;
            if a == 0 {
                out.push(format!("{who} unknown"));
            } else if a == self.me {
                out.push(format!("{who} is the owner"));
            } else if let Some(role) = roles.get_mut(&a) {
                wanted.insert(a);
                if role == "member" {
                    self.client.@@ll_club_set_role(«token, club.id, a, "admin"»)?;
                    *role = "admin".into();
                    out.push(format!("promoted {who}"));
                }
            } else {
                out.push(format!("{who} not a member"));
            }
        }
        let drop: Vec<i64> = roles.iter().filter(|(a, r)| *r == "admin" && !wanted.contains(*a)).map(|(a, _)| *a).collect();
        let mut handle_of = Vec::new();
        for ids in drop.chunks(50) {
            handle_of.extend(self.client.@@ll_athletes_get_many(«token, ids»)?.into_iter().map(|x| (x.handle, x.id)));
        }
        handle_of.sort();
        for (handle, a) in handle_of {
            self.client.@@ll_club_set_role(«token, club.id, a, "member"»)?;
            roles.insert(a, "member".into());
            out.push(format!("demoted {handle}"));
        }
        out.push(format!("{} admins", roles.values().filter(|r| *r == "admin").count()));
        Ok(out)
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut s = Script { client: liftlog::connect(), token: None, me: 0, ids: HashMap::new() };
    let mut out = Vec::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        if f.len() < 2 {
            continue;
        }
        let lines = if f[0] == "login" { s.login(f[1], f[2]) } else { s.run(f[0], f[1], &f[2..]) };
        out.extend(lines.unwrap());
    }
    let text: String = out.iter().map(|x| format!("{x}\n")).collect();
    io::stdout().write_all(text.as_bytes()).unwrap();
}
