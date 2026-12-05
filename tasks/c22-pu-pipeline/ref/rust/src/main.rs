mod pulse;

use pulse::Error;
use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::io::{self, Read, Write};
use std::rc::Rc;

fn kind(e: &Error) -> &'static str {
    match e {
        Error::Invalid(_) => "invalid",
        Error::NotFound(_) => "not_found",
        Error::Conflict(_) => "conflict",
        Error::Retryable(_) => "retryable",
    }
}

fn num(s: &str) -> i64 {
    s.parse().unwrap_or(0)
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = pulse::connect();
    let out: Rc<RefCell<Vec<String>>> = Rc::new(RefCell::new(Vec::new()));
    let last: Rc<RefCell<HashMap<i64, i64>>> = Rc::new(RefCell::new(HashMap::new()));
    let mut mine: Vec<i64> = Vec::new();

    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        let Some((&op, a)) = f.split_first() else { continue };
        let result: Result<String, Error> = match op {
            "source" => client.@@pu_open_source(«a[0]»).map(|()| "ok".to_string()),
            "map" => client.@@pu_map(«a[0], a[1], num(a[2]), num(a[3])»).map(|()| "ok".to_string()),
            "filter" => client.@@pu_filter(«a[0], a[1], num(a[2]), num(a[3])»).map(|()| "ok".to_string()),
            "window" => client.@@pu_window(«a[0], a[1], num(a[2])»).map(|()| "ok".to_string()),
            "debounce" => client.@@pu_debounce(«a[0], a[1], num(a[2])»).map(|()| "ok".to_string()),
            "merge" => client.@@pu_merge(«a[0], a[1], a[2]»).map(|()| "ok".to_string()),
            "watch" => {
                let id = Rc::new(Cell::new(0));
                let (me, out, last) = (Rc::clone(&id), Rc::clone(&out), Rc::clone(&last));
                let watcher: pulse::Callback = Box::new(move |ev| {
                    out.borrow_mut().push(format!("got {} {} {} {}", me.get(), ev.id, ev.tick, ev.value));
                    last.borrow_mut().insert(me.get(), ev.id);
                    true
                });
                client.@@pu_subscribe(«a[0], watcher»).map(|sub| {
                    id.set(sub);
                    mine.push(sub);
                    format!("watching {} as {sub}", a[0])
                })
            }
            "publish" => client.@@pu_publish(«a[0], num(a[1])»).map(|id| format!("published {id}")),
            "run" => client.@@pu_advance(«num(a[0])»).map(|n| format!("emitted {n}")),
            _ => continue,
        };
        let text = result.unwrap_or_else(|e| format!("error {}", kind(&e)));
        out.borrow_mut().push(text);
    }
    for sub in mine {
        let through = last.borrow().get(&sub).copied();
        let acked = match through {
            Some(id) => client.@@pu_ack(«sub, id»).expect("ack"),
            None => 0,
        };
        out.borrow_mut().push(format!("{sub} acked {acked}"));
        client.@@pu_unsubscribe(«sub»).expect("unsubscribe");
        out.borrow_mut().push(format!("{sub} closed"));
    }
    let text: String = out.borrow().iter().map(|l| format!("{l}\n")).collect();
    io::stdout().write_all(text.as_bytes()).unwrap();
}
