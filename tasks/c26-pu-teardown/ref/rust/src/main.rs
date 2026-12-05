mod pulse;

use pulse::Error;
use std::cell::Cell;
use std::collections::{HashMap, HashSet};
use std::io::{self, Read, Write};
use std::rc::Rc;

const TRIES: usize = 3;

fn visit(client: &mut pulse::Client, name: &str, kids: Vec<String>, seen: &mut HashSet<String>, order: &mut Vec<String>) {
    seen.insert(name.to_string());
    for child in kids {
        if !seen.contains(&child) {
            let grandkids = client.@@pu_children(«&child»).expect("children");
            visit(client, &child, grandkids, seen, order);
        }
    }
    order.push(name.to_string());
}

fn clean(client: &mut pulse::Client, sub: i64) -> String {
    let skipped = client.@@pu_skip_backlog(«sub»).expect("skip backlog");
    let failed = Rc::new(Cell::new(0));
    let count = Rc::clone(&failed);
    let handler: pulse::Callback = Box::new(move |ev| {
        if ev.value >= 0 {
            return true;
        }
        count.set(count.get() + 1);
        false
    });
    client.@@pu_attach(«sub, handler»).expect("attach");
    let mut moved = None;
    for _ in 0..TRIES {
        match client.@@pu_redrive(«sub») {
            Ok(n) => {
                moved = Some(n);
                break;
            }
            Err(Error::Retryable(_)) => {}
            Err(e) => panic!("{e}"),
        }
    }
    let purged = if moved.is_none() || failed.get() > 0 { client.@@pu_purge(«sub»).expect("purge") } else { 0 };
    let acked = client.@@pu_ack(«sub, i64::MAX»).expect("ack");
    client.@@pu_unsubscribe(«sub»).expect("unsubscribe");
    let how = moved.map_or_else(|| "stalled".to_string(), |m| format!("redriven {m}"));
    format!("  sub {sub} skipped {skipped} {how} purged {purged} acked {acked}\n")
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = pulse::connect();
    let mut on: HashMap<String, Vec<i64>> = HashMap::new();
    for sub in client.@@pu_subscriptions().expect("subscriptions") {
        let target = client.@@pu_target(«sub»).expect("target");
        on.entry(target).or_default().push(sub);
    }
    let mut out = String::new();
    for line in input.lines() {
        let name = line.trim();
        if name.is_empty() {
            continue;
        }
        let kids = match client.@@pu_children(«name») {
            Ok(kids) => kids,
            Err(Error::NotFound(_)) => {
                out.push_str(&format!("{name} missing\n"));
                continue;
            }
            Err(Error::Invalid(_)) => {
                out.push_str(&format!("{name} invalid\n"));
                continue;
            }
            Err(e) => panic!("{e}"),
        };
        out.push_str(&format!("teardown {name}\n"));
        let mut order = Vec::new();
        visit(&mut client, name, kids, &mut HashSet::new(), &mut order);
        for stream in order {
            for &sub in on.get(&stream).map(Vec::as_slice).unwrap_or_default() {
                out.push_str(&clean(&mut client, sub));
            }
            client.@@pu_drop_stream(«&stream»).expect("drop");
            out.push_str(&format!("  dropped {stream}\n"));
        }
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
