mod pulse;

use pulse::Error;
use std::cell::{Cell, RefCell};
use std::io::{self, Read, Write};
use std::rc::Rc;

const TRIES: i64 = 3;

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

/// Calls f until it stops failing with retryable, at most TRIES times; the
/// result comes with the number of calls made.
fn retried(mut f: impl FnMut() -> Result<i64, Error>) -> Result<(i64, i64), Error> {
    let mut k = 1;
    loop {
        match f() {
            Err(Error::Retryable(_)) if k < TRIES => k += 1,
            r => return r.map(|v| (v, k)),
        }
    }
}

fn handler_for(out: &Rc<RefCell<Vec<String>>>, id: &Rc<Cell<i64>>) -> pulse::Callback {
    let (out, id) = (Rc::clone(out), Rc::clone(id));
    Box::new(move |ev| {
        let ok = ev.value >= 0;
        out.borrow_mut().push(format!("got {} {} {} {}", id.get(), ev.id, ev.value, if ok { "ok" } else { "fail" }));
        ok
    })
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut client = pulse::connect();
    let out = Rc::new(RefCell::new(Vec::new()));

    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        let Some((&op, a)) = f.split_first() else { continue };
        let result: Result<String, Error> = match op {
            "watch" => {
                let id = Rc::new(Cell::new(0));
                let handler = handler_for(&out, &id);
                client.@@pu_subscribe(«a[0], handler»).map(|sub| {
                    id.set(sub);
                    format!("watching {} as {sub}", a[0])
                })
            }
            "attach" => {
                let sub = num(a[0]);
                let handler = handler_for(&out, &Rc::new(Cell::new(sub)));
                client.@@pu_attach(«sub, handler»).map(|n| format!("attached {sub} handled {n}"))
            }
            "detach" => client.@@pu_detach(«num(a[0])»).map(|()| format!("detached {}", a[0])),
            "status" => {
                let sub = num(a[0]);
                client.@@pu_target(«sub»).and_then(|target| {
                    let attached = client.@@pu_attached(«sub»)?;
                    Ok(format!("{sub} on {target} {}", if attached { "attached" } else { "detached" }))
                })
            }
            "publish" => retried(|| client.@@pu_publish(«a[0], num(a[1])»))
                .map(|(id, k)| format!("published {id} tries {k}")),
            "at" => client.@@pu_schedule(«a[0], num(a[1]), num(a[2])»).map(|()| "scheduled".to_string()),
            "cancel" => client.@@pu_cancel_scheduled(«a[0], num(a[1])»).map(|n| format!("cancelled {n}")),
            "run" => client.@@pu_advance(«num(a[0])»).map(|n| format!("emitted {n}")),
            "next" => match client.@@pu_next_due() {
                Err(Error::NotFound(_)) => Ok("next none".to_string()),
                r => r.map(|t| format!("next {t}")),
            },
            "now" => client.@@pu_now().map(|t| format!("now {t}")),
            "redrive" => {
                let sub = num(a[0]);
                retried(|| client.@@pu_redrive(«sub»)).map(|(n, k)| format!("redriven {sub} moved {n} tries {k}"))
            }
            "nack" => client.@@pu_nack(«num(a[0]), num(a[1])»).map(|()| "nacked".to_string()),
            "ack" => client.@@pu_ack(«num(a[0]), i64::MAX»).map(|n| format!("acked {n}")),
            _ => continue,
        };
        let text = match result {
            Ok(text) => text,
            Err(Error::Retryable(_)) => format!("gave up after {TRIES} tries"),
            Err(e) => format!("error {}", kind(&e)),
        };
        out.borrow_mut().push(text);
    }
    let text: String = out.borrow().iter().map(|l| format!("{l}\n")).collect();
    io::stdout().write_all(text.as_bytes()).unwrap();
}
