mod pulse;

use pulse::Error;
use std::cell::RefCell;
use std::fmt::Write as _;
use std::io::{self, Read, Write};
use std::rc::Rc;

#[derive(Default)]
struct Tally {
    handled: i64,
    rejected: i64,
    total: i64,
    top: Option<i64>,
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let lines: Vec<&str> = input.lines().filter(|l| !l.trim().is_empty()).collect();
    let mut client = pulse::connect();
    let mut out = String::new();
    let mut attached: Vec<(i64, Rc<RefCell<Tally>>)> = Vec::new();

    for line in &lines[..lines.len() - 1] {
        let f: Vec<i64> = line.split_whitespace().map(|x| x.parse().unwrap()).collect();
        let (sub, floor) = (f[0], f[1]);
        let tally = Rc::new(RefCell::new(Tally::default()));
        let mine = Rc::clone(&tally);
        let handler: pulse::Callback = Box::new(move |ev| {
            let mut t = mine.borrow_mut();
            if ev.value < floor {
                t.rejected += 1;
                return false;
            }
            t.handled += 1;
            t.total += ev.value;
            t.top = Some(ev.id);
            true
        });
        match client.@@pu_attach(«sub, handler») {
            Ok(n) => {
                attached.push((sub, tally));
                writeln!(out, "{sub} attached {n}").unwrap();
            }
            Err(Error::NotFound(_)) => writeln!(out, "{sub} missing").unwrap(),
            Err(Error::Conflict(_)) => writeln!(out, "{sub} busy").unwrap(),
            Err(e) => panic!("{e}"),
        }
    }
    let until: i64 = lines[lines.len() - 1].split_whitespace().nth(1).unwrap().parse().unwrap();
    match client.@@pu_advance_to(«until») {
        Ok(n) => writeln!(out, "clock {until} emitted {n}").unwrap(),
        Err(Error::Invalid(_)) => writeln!(out, "cannot advance to {until}").unwrap(),
        Err(e) => panic!("{e}"),
    }
    for (sub, tally) in attached {
        let t = tally.borrow();
        let acked = match t.top {
            Some(top) => client.@@pu_ack(«sub, top»).expect("ack"),
            None => 0,
        };
        writeln!(out, "{sub} handled {} rejected {} sum {} acked {acked}", t.handled, t.rejected, t.total).unwrap();
        client.@@pu_detach(«sub»).expect("detach");
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
