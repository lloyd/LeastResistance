mod gridline;
mod ledger;
mod parcelpost;
mod quant;

use gridline::{Error as GlError, Rect};
use ledger::Error as LgError;
use parcelpost::Error as PpError;
use quant::{Error as QuError, Quantity};
use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{self, Read, Write};

const TRIES: usize = 3;

fn gl_kind(e: &GlError) -> &'static str {
    match e {
        GlError::Invalid(_) => "invalid",
        GlError::NotFound(_) => "not_found",
        GlError::Conflict(_) => "conflict",
        GlError::OutOfBounds(_) => "out_of_bounds",
        GlError::Busy(_) => "busy",
        GlError::Locked(_) => "locked",
        GlError::Unreachable(_) => "unreachable",
        GlError::Full(_) => "full",
    }
}

fn qu_kind(e: &QuError) -> &'static str {
    match e {
        QuError::Invalid(_) => "invalid",
        QuError::NotFound(_) => "not_found",
        QuError::Conflict(_) => "conflict",
        QuError::Denied(_) => "denied",
        QuError::Busy(_) => "busy",
        QuError::Mismatch(_) => "mismatch",
        QuError::Inexact(_) => "inexact",
        QuError::Insufficient(_) => "insufficient",
        QuError::Overflow(_) => "overflow",
        QuError::Full(_) => "full",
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

struct Bin {
    x: i64,
    y: i64,
    stock: i64,
}

struct Depot {
    grid: gridline::Client,
    units: quant::Client,
    post: parcelpost::Client,
    books: ledger::Client,
    account: String,
    dock: String,
    map: String,
    value: String,
    date: i64,
    /// Every SKU's bins, by row-major order.
    bins: HashMap<i64, Vec<Bin>>,
    items: HashMap<i64, Result<(Quantity, Quantity), &'static str>>,
    shipped: i64,
    cost: i64,
    postage: i64,
}

impl Depot {
    /// Reads the map once: the bins of every SKU, in row-major order,
    /// leaving out locked cells.
    fn setup(&mut self) -> Result<(), GlError> {
        let area = self.grid.@@gl_extent(«&self.map»)?;
        let skus = self.grid.@@gl_read_rect(«&self.map, "sku", area»)?;
        let stock = self.grid.@@gl_read_rect(«&self.map, "stock", area»)?;
        let locks = self.grid.@@gl_locks(«&self.map»)?;
        for y in 0..area.h {
            for x in 0..area.w {
                let i = (y * area.w + x) as usize;
                let locked = locks.iter().any(|(_, r)| r.x <= x && x < r.x + r.w && r.y <= y && y < r.y + r.h);
                if skus[i] != 0 && !locked {
                    self.bins.entry(skus[i]).or_default().push(Bin { x, y, stock: stock[i] });
                }
            }
        }
        Ok(())
    }

    /// The SKU's unit mass and unit cost, loaded once per run.
    fn item(&mut self, sku: i64) -> Result<(Quantity, Quantity), &'static str> {
        if !self.items.contains_key(&sku) {
            let got = self
                .units
                .@@qu_load(«&format!("mass_{sku}")»)
                .and_then(|mass| Ok((mass, self.units.@@qu_load(«&format!("cost_{sku}")»)?)))
                .map_err(|e| qu_kind(&e));
            self.items.insert(sku, got);
        }
        self.items[&sku].clone()
    }

    /// Shifts a bin's stock, trying again while busy, up to tries attempts
    /// (None for no limit).
    fn shift(&mut self, sku: i64, at: usize, delta: i64, tries: Option<usize>) -> Result<(), GlError> {
        let (x, y) = {
            let b = &self.bins[&sku][at];
            (b.x, b.y)
        };
        let mut n = 0;
        loop {
            match self.grid.@@gl_shift(«&self.map, "stock", Rect { x, y, w: 1, h: 1 }, delta») {
                Ok(_) => {
                    self.bins.get_mut(&sku).unwrap()[at].stock += delta;
                    return Ok(());
                }
                Err(GlError::Busy(m)) => {
                    n += 1;
                    if Some(n) == tries {
                        return Err(GlError::Busy(m));
                    }
                }
                Err(e) => return Err(e),
            }
        }
    }

    fn put_back(&mut self, sku: i64, taken: &[(usize, i64)]) {
        for &(at, n) in taken {
            self.shift(sku, at, n, None).unwrap();
        }
    }

    /// Takes qty units from the SKU's bins: the bins (by position) and
    /// amounts taken, or what to print.
    fn take(&mut self, sku: i64, qty: i64) -> Result<Vec<(usize, i64)>, String> {
        let mut plan = Vec::new();
        let mut left = qty;
        for (at, b) in self.bins.get(&sku).map(|v| v.as_slice()).unwrap_or(&[]).iter().enumerate() {
            if left == 0 {
                break;
            }
            if b.stock > 0 {
                let n = b.stock.min(left);
                plan.push((at, n));
                left -= n;
            }
        }
        if left > 0 {
            return Err("short".to_string());
        }
        let mut taken = Vec::new();
        for (at, n) in plan {
            if let Err(e) = self.shift(sku, at, -n, Some(TRIES)) {
                self.put_back(sku, &taken);
                return Err(gl_kind(&e).to_string());
            }
            taken.push((at, n));
        }
        Ok(taken)
    }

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

    fn withdraw(&mut self, amount: i64) -> Result<(), QuError> {
        let q = Quantity::new(amount, "ct");
        let mut n = 0;
        loop {
            match self.units.@@qu_withdraw(«&self.value, &q») {
                Ok(_) => return Ok(()),
                Err(QuError::Busy(m)) => {
                    n += 1;
                    if n == TRIES {
                        return Err(QuError::Busy(m));
                    }
                }
                Err(e) => return Err(e),
            }
        }
    }

    fn refund(&mut self, amount: i64) {
        let q = Quantity::new(amount, "ct");
        loop {
            match self.units.@@qu_deposit(«&self.value, &q») {
                Err(QuError::Busy(_)) => {}
                r => {
                    r.unwrap();
                    return;
                }
            }
        }
    }

    /// Posts the draft: the entry's sequence number, or None if no post committed.
    fn post(&mut self, draft: i64, key: &str) -> Result<Option<i64>, LgError> {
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

    /// The entry's sequence number, or the kind of the failure.
    fn book(&mut self, key: &str, carrier: &str, cost: i64, price: i64) -> Result<i64, &'static str> {
        let draft = self.books.@@lg_new_draft(«"ord"»).unwrap();
        let shipping = format!("shipping:{carrier}");
        let lines = [("cogs", cost), ("inventory", -cost), (shipping.as_str(), price), ("postage", -price)];
        let mut posted = Ok(None);
        for (account, amount) in lines {
            if let Err(e) = self.books.@@lg_draft_add(«draft, account, amount») {
                posted = Err(e);
                break;
            }
        }
        if posted.is_ok() {
            posted = self.post(draft, key);
        }
        let why = match posted {
            Ok(Some(seq)) => return Ok(seq),
            Ok(None) => "retryable",
            Err(e) => lg_kind(&e),
        };
        self.books.@@lg_draft_discard(«draft»).unwrap();
        Err(why)
    }

    fn order(&mut self, f: &[&str]) -> String {
        let (oid, dst, carrier, service) = (f[0], f[3], f[7], f[8]);
        let n: Vec<i64> = [1, 2, 4, 5, 6].iter().map(|&k| f[k].parse().unwrap()).collect();
        let (sku, qty, length, width, height) = (n[0], n[1], n[2], n[3], n[4]);
        let key = format!("ord:{oid}");
        match self.books.@@lg_entry_by_key(«&key») {
            Ok(seq) => return format!("booked {seq}"),
            Err(LgError::NotFound(_)) => {}
            Err(e) => return lg_kind(&e).to_string(),
        }
        let (mass, unit_cost) = match self.item(sku) {
            Ok(it) => it,
            Err(why) => return why.to_string(),
        };
        let units = &mut self.units;
        let worked = units
            .@@qu_scale(«&mass, qty, 1, "exact"»)
            .and_then(|m| units.@@qu_convert(«&m, "g", "ceil"»))
            .and_then(|w| Ok((w.amount, units.@@qu_scale(«&unit_cost, qty, 1, "exact"»)?)))
            .and_then(|(w, c)| Ok((w, units.@@qu_convert(«&c, "ct", "exact"»)?.amount)));
        let (weight, cost) = match worked {
            Ok(v) => v,
            Err(e) => return qu_kind(&e).to_string(),
        };
        let taken = match self.take(sku, qty) {
            Ok(t) => t,
            Err(why) => return why,
        };
        let account = self.account.clone();
        let parcel = match self.post.@@pp_create_parcel(«&account, weight, length, width, height») {
            Ok(p) => p,
            Err(e) => {
                self.put_back(sku, &taken);
                return pp_kind(&e).to_string();
            }
        };
        let dock = self.dock.clone();
        let label = match self.post.@@pp_set_route(«&parcel, &dock, dst»).and_then(|()| self.buy(&parcel, carrier, service)) {
            Ok(label) => label,
            Err(e) => {
                self.post.@@pp_cancel_parcel(«&parcel»).unwrap();
                self.put_back(sku, &taken);
                return pp_kind(&e).to_string();
            }
        };
        let price = self.post.@@pp_label_price(«&label»).unwrap();
        let why = match self.withdraw(cost) {
            Err(e) => format!("unvalued {}", qu_kind(&e)),
            Ok(()) => match self.book(&key, carrier, cost, price) {
                Ok(seq) => {
                    self.shipped += 1;
                    self.cost += cost;
                    self.postage += price;
                    return format!("shipped {parcel} {label} weight {weight} cost {cost} price {price} as {seq}");
                }
                Err(why) => {
                    self.refund(cost);
                    format!("voided {why}")
                }
            },
        };
        self.void(&label);
        self.post.@@pp_cancel_parcel(«&parcel»).unwrap();
        self.put_back(sku, &taken);
        why
    }

    fn summary(&mut self) -> String {
        let value = match self.units.@@qu_load(«&self.value»).and_then(|q| self.units.@@qu_format(«&q»)) {
            Ok(text) => text,
            Err(e) => qu_kind(&e).to_string(),
        };
        format!("shipped {} cost {} postage {} value {value}", self.shipped, self.cost, self.postage)
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).unwrap();
    let mut cfg: HashMap<&str, Vec<&str>> = HashMap::new();
    let mut orders = Vec::new();
    for line in input.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        match f.split_first() {
            Some((&"order", rest)) => orders.push(rest.to_vec()),
            Some((head, rest)) => {
                cfg.insert(head, rest.to_vec());
            }
            None => {}
        }
    }
    let mut d = Depot {
        grid: gridline::connect(),
        units: quant::connect(),
        post: parcelpost::connect(),
        books: ledger::connect(),
        account: cfg["account"][0].to_string(),
        dock: cfg["dock"][0].to_string(),
        map: cfg["map"][0].to_string(),
        value: cfg["value"][0].to_string(),
        date: cfg["date"][0].parse().unwrap(),
        bins: HashMap::new(),
        items: HashMap::new(),
        shipped: 0,
        cost: 0,
        postage: 0,
    };
    let mut out = String::new();
    if let Err(e) = d.setup() {
        writeln!(out, "map: {}", gl_kind(&e)).unwrap();
    } else {
        for f in &orders {
            let r = d.order(f);
            writeln!(out, "{}: {r}", f[0]).unwrap();
        }
        writeln!(out, "{}", d.summary()).unwrap();
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
