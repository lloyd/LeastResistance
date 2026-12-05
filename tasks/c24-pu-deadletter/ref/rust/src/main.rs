mod pulse;

use std::cell::RefCell;
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};
use std::rc::Rc;

const PAGE: i64 = 100;

#[derive(Default)]
struct Seen {
    tries: HashMap<i64, i64>,
    handled: i64,
    failed: i64,
    top: Option<i64>,
}

fn kind(e: &pulse::Error) -> &'static str {
    match e {
        pulse::Error::Invalid(_) => "invalid",
        pulse::Error::NotFound(_) => "not_found",
        pulse::Error::Conflict(_) => "conflict",
        pulse::Error::Retryable(_) => "retryable",
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let (mut stream, mut ticks, mut rounds) = (String::new(), 0, 0);
    let mut flaky: HashMap<i64, i64> = HashMap::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        match f.as_slice() {
            ["watch", s] => stream = s.to_string(),
            ["flaky", v, t] => {
                flaky.insert(v.parse().unwrap(), t.parse().unwrap());
            }
            ["run", t] => ticks = t.parse().unwrap(),
            ["rounds", r] => rounds = r.parse().unwrap(),
            _ => {}
        }
    }
    let mut client = pulse::connect();
    let seen = Rc::new(RefCell::new(Seen::default()));
    let state = Rc::clone(&seen);
    let handler: pulse::Callback = Box::new(move |ev| {
        let mut s = state.borrow_mut();
        let n = s.tries.entry(ev.id).or_insert(0);
        *n += 1;
        if *n <= flaky.get(&ev.value).copied().unwrap_or(0) {
            s.failed += 1;
            return false;
        }
        s.handled += 1;
        s.top = Some(s.top.map_or(ev.id, |t| t.max(ev.id)));
        true
    });

    let sub = match client.@@pu_subscribe(«&stream, handler») {
        Ok(sub) => sub,
        Err(e) => {
            println!("error {}", kind(&e));
            return;
        }
    };
    let mut out = format!("watching {stream} as {sub}\n");
    let emitted = client.@@pu_advance(«ticks»).expect("advance");
    let (handled, failed) = (seen.borrow().handled, seen.borrow().failed);
    writeln!(out, "run emitted {emitted} handled {handled} failed {failed}").unwrap();
    let mut left = failed;
    for k in 1..=rounds {
        if left == 0 {
            break;
        }
        let moved = client.@@pu_redrive(«sub»).expect("redrive");
        left -= moved;
        writeln!(out, "round {k} moved {moved} left {left}").unwrap();
    }
    if left > 0 {
        let mut after = 0;
        loop {
            let page = client.@@pu_dead_letters(«sub, after, PAGE»).expect("dead letters");
            for e in &page {
                writeln!(out, "dead {} {} {}", e.id, e.tick, e.value).unwrap();
            }
            match page.last() {
                Some(last) if page.len() as i64 == PAGE => after = last.id,
                _ => break,
            }
        }
        writeln!(out, "purged {}", client.@@pu_purge(«sub»).expect("purge")).unwrap();
    }
    let top = seen.borrow().top;
    let acked = match top {
        Some(top) => client.@@pu_ack(«sub, top»).expect("ack"),
        None => 0,
    };
    writeln!(out, "acked {acked}").unwrap();
    client.@@pu_unsubscribe(«sub»).expect("unsubscribe");
    writeln!(out, "closed {sub}").unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
