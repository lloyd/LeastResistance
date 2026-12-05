mod ledger;
mod parcelpost;

use ledger::Error as LgError;
use parcelpost::Error as PpError;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const TRIES: usize = 3;
const POSTAGE: &str = "postage";

fn lg_kind(e: &LgError) -> &'static str {
    match e {
        LgError::Invalid(_) => "invalid",
        LgError::NotFound(_) => "not_found",
        LgError::Conflict(_) => "conflict",
        LgError::Unbalanced(_) => "unbalanced",
        LgError::Closed(_) => "closed",
        LgError::Retryable(_) => "retryable",
    }
}

fn pp_kind(e: &PpError) -> &'static str {
    match e {
        PpError::Invalid(_) => "invalid",
        PpError::NotFound(_) => "not_found",
        PpError::Conflict(_) => "conflict",
        PpError::Denied(_) => "denied",
        PpError::BadAddress(_) => "bad_address",
        PpError::Unavailable(_) => "unavailable",
        PpError::Expired(_) => "expired",
        PpError::Insufficient(_) => "insufficient",
        PpError::Retryable(_) => "retryable",
        PpError::Illegal(_) => "illegal",
    }
}

struct Shipper {
    post: parcelpost::Client,
    books: ledger::Client,
    account: String,
    date: i64,
    shipped: i64,
    cost: i64,
}

impl Shipper {
    /// Buys a label for the parcel, or returns the failure that ends trying.
    fn buy(&mut self, parcel: &str, carrier: &str, service: &str) -> Result<String, PpError> {
        let mut quote = self.post.@@pp_get_quote(«parcel, carrier, service»)?;
        let mut failed = 0;
        loop {
            match self.post.@@pp_buy_label(«&quote») {
                Err(PpError::Retryable(m)) => {
                    failed += 1;
                    if failed == TRIES {
                        return Err(PpError::Retryable(m));
                    }
                }
                Err(PpError::Expired(_)) => quote = self.post.@@pp_get_quote(«parcel, carrier, service»)?,
                r => return r,
            }
        }
    }

    /// The entry's sequence number, or None if no post committed.
    fn charge(&mut self, draft: i64, key: &str) -> Result<Option<i64>, LgError> {
        for _ in 0..TRIES {
            match self.books.@@lg_post(«draft, key, self.date») {
                Err(LgError::Retryable(_)) => {}
                r => return r.map(Some),
            }
        }
        // A retryable failure may hide a commit, and only the key can tell.
        match self.books.@@lg_entry_by_key(«key») {
            Ok(seq) => Ok(Some(seq)),
            Err(LgError::NotFound(_)) => Ok(None),
            Err(e) => panic!("{e}"),
        }
    }

    fn void(&mut self, label: &str) {
        loop {
            match self.post.@@pp_void_label(«label») {
                Err(PpError::Retryable(_)) => {}
                r => {
                    r.unwrap();
                    return;
                }
            }
        }
    }

    fn order(&mut self, f: &[&str]) -> String {
        let (oid, src, dst, carrier, service) = (f[1], f[2], f[3], f[8], f[9]);
        let dims: Vec<i64> = f[4..8].iter().map(|x| x.parse().unwrap()).collect();
        let key = format!("ship:{oid}");
        match self.books.@@lg_entry_by_key(«&key») {
            Ok(seq) => return format!("booked {seq}"),
            Err(LgError::NotFound(_)) => {}
            Err(e) => return lg_kind(&e).to_string(),
        }
        let account = self.account.clone();
        let parcel = match self.post.@@pp_create_parcel(«&account, dims[0], dims[1], dims[2], dims[3]») {
            Ok(p) => p,
            Err(e) => return pp_kind(&e).to_string(),
        };
        let label = match self.post.@@pp_set_route(«&parcel, src, dst»).and_then(|()| self.buy(&parcel, carrier, service)) {
            Ok(label) => label,
            Err(e) => {
                self.post.@@pp_cancel_parcel(«&parcel»).unwrap();
                return pp_kind(&e).to_string();
            }
        };
        let price = self.post.@@pp_label_price(«&label»).unwrap();
        let draft = self.books.@@lg_new_draft(«"ship"»).unwrap();
        let expense = format!("shipping:{carrier}");
        let booked = self
            .books
            .@@lg_draft_add(«draft, &expense, price»)
            .and_then(|()| self.books.@@lg_draft_add(«draft, POSTAGE, -price»))
            .and_then(|()| self.charge(draft, &key));
        let why = match booked {
            Ok(Some(seq)) => {
                self.shipped += 1;
                self.cost += price;
                return format!("shipped {parcel} {label} {price} as {seq}");
            }
            Ok(None) => "retryable",
            Err(e) => lg_kind(&e),
        };
        self.books.@@lg_draft_discard(«draft»).unwrap();
        self.void(&label);
        self.post.@@pp_cancel_parcel(«&parcel»).unwrap();
        format!("voided {why}")
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let lines: Vec<Vec<&str>> =
        input.lines().map(|l| l.split_whitespace().collect::<Vec<_>>()).filter(|f| !f.is_empty()).collect();
    let mut s = Shipper {
        post: parcelpost::connect(),
        books: ledger::connect(),
        account: lines[0][1].to_string(),
        date: lines[1][1].parse().unwrap(),
        shipped: 0,
        cost: 0,
    };
    let mut out = String::new();
    for f in &lines[2..] {
        let r = s.order(f);
        writeln!(out, "{}: {r}", f[1]).unwrap();
    }
    let balance = match s.post.@@pp_balance(«&s.account») {
        Ok(b) => b.to_string(),
        Err(e) => pp_kind(&e).to_string(),
    };
    writeln!(out, "shipped {} cost {} balance {balance}", s.shipped, s.cost).unwrap();
    io::stdout().write_all(out.as_bytes()).unwrap();
}
