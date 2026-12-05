//! A ledger that replays account commands from stdin. Money is integer cents throughout.

use std::collections::{BTreeMap, HashSet};
use std::fmt;
use std::io::{self, Read, Write};

const CAP: i64 = 10_000_000_000;
const MAX_SPLIT: usize = 10;
const MAX_BASIS_POINTS: i64 = 1000;
const BASIS: i64 = 10_000;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum Error {
    /// The command's shape is wrong; this is reported before anything else is checked.
    BadCommand,
    UnknownAccount,
    AccountExists,
    Frozen,
    Insufficient,
    LimitExceeded,
    SameAccount,
    DuplicateAccount,
    TooSmall,
    UnknownHold,
    BalanceNotZero,
    HoldsPending,
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(match self {
            Error::BadCommand => "bad command",
            Error::UnknownAccount => "unknown account",
            Error::AccountExists => "account exists",
            Error::Frozen => "account frozen",
            Error::Insufficient => "insufficient funds",
            Error::LimitExceeded => "limit exceeded",
            Error::SameAccount => "same account",
            Error::DuplicateAccount => "duplicate account",
            Error::TooSmall => "amount too small",
            Error::UnknownHold => "unknown hold",
            Error::BalanceNotZero => "balance not zero",
            Error::HoldsPending => "holds pending",
        })
    }
}

type Result<T> = std::result::Result<T, Error>;

/// Rounds `num / den` (with `den > 0`) to the nearest integer, ties to even.
fn round_half_even(num: i64, den: i64) -> i64 {
    // Euclidean division keeps the remainder non-negative for negative numerators.
    let (mut q, r) = (num.div_euclid(den), num.rem_euclid(den));
    if 2 * r > den || (2 * r == den && q % 2 != 0) {
        q += 1;
    }
    q
}

struct Money(i64, bool);

impl fmt::Display for Money {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let Money(cents, signed) = *self;
        let sign = if cents < 0 {
            "-"
        } else if signed && cents > 0 {
            "+"
        } else {
            ""
        };
        let abs = cents.unsigned_abs();
        write!(f, "{}{}.{:02}", sign, abs / 100, abs % 100)
    }
}

fn plain(cents: i64) -> Money {
    Money(cents, false)
}

fn signed(cents: i64) -> Money {
    Money(cents, true)
}

fn digits(s: &str, max: usize) -> bool {
    !s.is_empty() && s.len() <= max && s.bytes().all(|b| b.is_ascii_digit()) && (s == "0" || !s.starts_with('0'))
}

fn parse_name(s: &str) -> Result<&str> {
    let mut bytes = s.bytes();
    let first_ok = bytes.next().is_some_and(|b| b.is_ascii_lowercase());
    let rest_ok = bytes.all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_');
    if first_ok && rest_ok && s.len() <= 16 {
        Ok(s)
    } else {
        Err(Error::BadCommand)
    }
}

fn parse_amount(s: &str, allow_zero: bool) -> Result<i64> {
    let (whole, part) = match s.split_once('.') {
        Some((w, p)) if p.len() == 2 && p.bytes().all(|b| b.is_ascii_digit()) => (w, p),
        Some(_) => return Err(Error::BadCommand),
        None => (s, "00"),
    };
    if !digits(whole, 9) {
        return Err(Error::BadCommand);
    }
    let cents = whole.parse::<i64>().map_err(|_| Error::BadCommand)? * 100
        + part.parse::<i64>().map_err(|_| Error::BadCommand)?;
    if cents > CAP || (cents == 0 && !allow_zero) {
        return Err(Error::BadCommand);
    }
    Ok(cents)
}

fn parse_count(s: &str) -> Result<i64> {
    if s == "0" || !digits(s, 9) {
        return Err(Error::BadCommand);
    }
    s.parse().map_err(|_| Error::BadCommand)
}

fn parse_basis_points(s: &str) -> Result<i64> {
    let body = s.strip_prefix('-').unwrap_or(s);
    if !digits(body, 4) || s == "-0" {
        return Err(Error::BadCommand);
    }
    let v: i64 = s.parse().map_err(|_| Error::BadCommand)?;
    if v.abs() > MAX_BASIS_POINTS {
        return Err(Error::BadCommand);
    }
    Ok(v)
}

fn arity(args: &[&str], low: usize, high: usize) -> Result<()> {
    if (low..=high).contains(&args.len()) {
        Ok(())
    } else {
        Err(Error::BadCommand)
    }
}

struct Entry {
    line: usize,
    kind: &'static str,
    cents: i64,
}

struct Account {
    limit: i64,
    balance: i64,
    held: i64,
    holds: usize,
    frozen: bool,
    history: Vec<Entry>,
}

impl Account {
    fn new(limit: i64) -> Self {
        Account { limit, balance: 0, held: 0, holds: 0, frozen: false, history: Vec::new() }
    }

    fn available(&self) -> i64 {
        self.balance - self.held
    }

    fn check_active(&self) -> Result<()> {
        if self.frozen {
            Err(Error::Frozen)
        } else {
            Ok(())
        }
    }

    fn check_debit(&self, cents: i64) -> Result<()> {
        if self.available() - cents < -self.limit {
            Err(Error::Insufficient)
        } else {
            Ok(())
        }
    }

    fn check_credit(&self, cents: i64) -> Result<()> {
        if self.balance + cents > CAP {
            Err(Error::LimitExceeded)
        } else {
            Ok(())
        }
    }

    fn post(&mut self, line: usize, kind: &'static str, cents: i64) {
        self.balance += cents;
        self.history.push(Entry { line, kind, cents });
    }
}

struct Hold {
    account: String,
    cents: i64,
}

#[derive(Default)]
struct Ledger {
    // A BTreeMap keeps names in byte order for every listing.
    accounts: BTreeMap<String, Account>,
    // Ids only grow, so the BTreeMap also lists holds in id order.
    holds: BTreeMap<i64, Hold>,
    next_hold: i64,
    out: Vec<String>,
}

impl Ledger {
    fn new() -> Self {
        Ledger { next_hold: 1, ..Default::default() }
    }

    fn run(&mut self, line: usize, text: &str) {
        let fields: Vec<&str> = text.split([' ', '\t']).filter(|f| !f.is_empty()).collect();
        let Some((&name, args)) = fields.split_first() else {
            return;
        };
        if name.starts_with('#') {
            return;
        }
        if let Err(err) = self.dispatch(line, name, args) {
            self.out.push(format!("error {line}: {err}"));
        }
    }

    fn dispatch(&mut self, line: usize, name: &str, args: &[&str]) -> Result<()> {
        match name {
            "open" => self.open(args),
            "close" => self.close(args),
            "deposit" => self.deposit(line, args),
            "withdraw" => self.withdraw(line, args),
            "transfer" => self.transfer(line, args),
            "split" => self.split(line, args),
            "interest" => self.interest(line, args),
            "accrue" => self.accrue(line, args),
            "hold" => self.hold(args),
            "release" => self.release(args),
            "capture" => self.capture(line, args),
            "limit" => self.set_limit(args),
            "rename" => self.rename(args),
            "freeze" => self.set_frozen(args, true),
            "unfreeze" => self.set_frozen(args, false),
            "show" => self.show(args),
            "holds" => self.list_holds(args),
            "history" => self.history(args),
            "top" => self.top(args),
            _ => Err(Error::BadCommand),
        }
    }

    fn account(&self, name: &str) -> Result<&Account> {
        self.accounts.get(name).ok_or(Error::UnknownAccount)
    }

    fn account_mut(&mut self, name: &str) -> Result<&mut Account> {
        self.accounts.get_mut(name).ok_or(Error::UnknownAccount)
    }

    fn named(args: &[&str]) -> Result<String> {
        arity(args, 1, 1)?;
        Ok(parse_name(args[0])?.to_string())
    }

    fn name_and_amount(args: &[&str]) -> Result<(String, i64)> {
        arity(args, 2, 2)?;
        Ok((parse_name(args[0])?.to_string(), parse_amount(args[1], false)?))
    }

    fn open(&mut self, args: &[&str]) -> Result<()> {
        arity(args, 1, 2)?;
        let name = parse_name(args[0])?;
        let limit = match args.get(1) {
            Some(text) => parse_amount(text, true)?,
            None => 0,
        };
        if self.accounts.contains_key(name) {
            return Err(Error::AccountExists);
        }
        self.accounts.insert(name.to_string(), Account::new(limit));
        Ok(())
    }

    fn close(&mut self, args: &[&str]) -> Result<()> {
        let name = Self::named(args)?;
        let account = self.account(&name)?;
        if account.balance != 0 {
            return Err(Error::BalanceNotZero);
        }
        if account.holds > 0 {
            return Err(Error::HoldsPending);
        }
        self.accounts.remove(&name);
        Ok(())
    }

    fn deposit(&mut self, line: usize, args: &[&str]) -> Result<()> {
        let (name, cents) = Self::name_and_amount(args)?;
        let account = self.account_mut(&name)?;
        account.check_active()?;
        account.check_credit(cents)?;
        account.post(line, "deposit", cents);
        Ok(())
    }

    fn withdraw(&mut self, line: usize, args: &[&str]) -> Result<()> {
        let (name, cents) = Self::name_and_amount(args)?;
        let account = self.account_mut(&name)?;
        account.check_active()?;
        account.check_debit(cents)?;
        account.post(line, "withdraw", -cents);
        Ok(())
    }

    fn transfer(&mut self, line: usize, args: &[&str]) -> Result<()> {
        arity(args, 3, 3)?;
        let (from, to) = (parse_name(args[0])?, parse_name(args[1])?);
        let cents = parse_amount(args[2], false)?;
        let source = self.account(from)?;
        let target = self.account(to)?;
        if from == to {
            return Err(Error::SameAccount);
        }
        source.check_active()?;
        target.check_active()?;
        source.check_debit(cents)?;
        target.check_credit(cents)?;
        self.account_mut(from)?.post(line, "transfer", -cents);
        self.account_mut(to)?.post(line, "transfer", cents);
        Ok(())
    }

    fn split(&mut self, line: usize, args: &[&str]) -> Result<()> {
        arity(args, 3, MAX_SPLIT + 2)?;
        let from = parse_name(args[0])?;
        let cents = parse_amount(args[1], false)?;
        let names = args[2..].iter().map(|n| parse_name(n)).collect::<Result<Vec<_>>>()?;
        let source = self.account(from)?;
        let targets = names.iter().map(|n| self.account(n)).collect::<Result<Vec<_>>>()?;
        if names.contains(&from) {
            return Err(Error::SameAccount);
        }
        if names.iter().collect::<HashSet<_>>().len() != names.len() {
            return Err(Error::DuplicateAccount);
        }
        source.check_active()?;
        for target in &targets {
            target.check_active()?;
        }
        source.check_debit(cents)?;
        let k = names.len() as i64;
        let shares: Vec<i64> = (0..k).map(|i| cents / k + i64::from(i < cents % k)).collect();
        if shares.contains(&0) {
            return Err(Error::TooSmall);
        }
        for (target, &share) in targets.iter().zip(&shares) {
            target.check_credit(share)?;
        }
        self.account_mut(from)?.post(line, "split", -cents);
        for (name, &share) in names.iter().zip(&shares) {
            self.account_mut(name)?.post(line, "split", share);
        }
        Ok(())
    }

    fn interest(&mut self, line: usize, args: &[&str]) -> Result<()> {
        arity(args, 2, 2)?;
        let name = parse_name(args[0])?;
        let basis_points = parse_basis_points(args[1])?;
        self.account(name)?.check_active()?;
        self.add_interest(line, name.to_string(), basis_points)
    }

    fn accrue(&mut self, line: usize, args: &[&str]) -> Result<()> {
        arity(args, 1, 1)?;
        let basis_points = parse_basis_points(args[0])?;
        let names: Vec<String> = self.accounts.iter().filter(|(_, a)| !a.frozen).map(|(n, _)| n.clone()).collect();
        for name in names {
            // An account whose balance would leave the range is skipped, not an error.
            let _ = self.add_interest(line, name, basis_points);
        }
        Ok(())
    }

    fn add_interest(&mut self, line: usize, name: String, basis_points: i64) -> Result<()> {
        let account = self.account_mut(&name)?;
        let delta = round_half_even(account.balance * basis_points, BASIS);
        if (account.balance + delta).abs() > CAP {
            return Err(Error::LimitExceeded);
        }
        if delta != 0 {
            account.post(line, "interest", delta);
        }
        self.out.push(format!("interest {name} {}", signed(delta)));
        Ok(())
    }

    fn hold(&mut self, args: &[&str]) -> Result<()> {
        let (name, cents) = Self::name_and_amount(args)?;
        let account = self.account_mut(&name)?;
        account.check_active()?;
        account.check_debit(cents)?;
        account.held += cents;
        account.holds += 1;
        let id = self.next_hold;
        self.next_hold += 1;
        self.holds.insert(id, Hold { account: name, cents });
        self.out.push(format!("hold {id}"));
        Ok(())
    }

    fn find_hold(&self, args: &[&str]) -> Result<i64> {
        arity(args, 1, 1)?;
        let id = parse_count(args[0])?;
        if self.holds.contains_key(&id) {
            Ok(id)
        } else {
            Err(Error::UnknownHold)
        }
    }

    /// Removes a hold and returns its account's name and the held amount.
    fn drop_hold(&mut self, id: i64) -> (String, i64) {
        let hold = self.holds.remove(&id).expect("hold was looked up first");
        let account = self.accounts.get_mut(&hold.account).expect("a hold's account stays open");
        account.held -= hold.cents;
        account.holds -= 1;
        (hold.account, hold.cents)
    }

    fn release(&mut self, args: &[&str]) -> Result<()> {
        let id = self.find_hold(args)?;
        self.drop_hold(id);
        Ok(())
    }

    fn capture(&mut self, line: usize, args: &[&str]) -> Result<()> {
        let id = self.find_hold(args)?;
        let hold = &self.holds[&id];
        let account = self.account(&hold.account)?;
        account.check_active()?;
        if account.balance - hold.cents < -CAP {
            return Err(Error::LimitExceeded);
        }
        let (name, cents) = self.drop_hold(id);
        self.account_mut(&name)?.post(line, "capture", -cents);
        Ok(())
    }

    fn set_limit(&mut self, args: &[&str]) -> Result<()> {
        arity(args, 2, 2)?;
        let name = parse_name(args[0])?;
        let limit = parse_amount(args[1], true)?;
        self.account_mut(name)?.limit = limit;
        Ok(())
    }

    fn rename(&mut self, args: &[&str]) -> Result<()> {
        arity(args, 2, 2)?;
        let (old, new) = (parse_name(args[0])?, parse_name(args[1])?);
        self.account(old)?;
        if self.accounts.contains_key(new) {
            return Err(Error::AccountExists);
        }
        let account = self.accounts.remove(old).expect("checked above");
        self.accounts.insert(new.to_string(), account);
        // Holds name their account, so they must follow it.
        for hold in self.holds.values_mut().filter(|h| h.account == old) {
            hold.account = new.to_string();
        }
        Ok(())
    }

    fn set_frozen(&mut self, args: &[&str], frozen: bool) -> Result<()> {
        let name = Self::named(args)?;
        self.account_mut(&name)?.frozen = frozen;
        Ok(())
    }

    fn show(&mut self, args: &[&str]) -> Result<()> {
        let name = Self::named(args)?;
        let a = self.account(&name)?;
        let mut text = format!(
            "{name} balance={} available={} limit={} holds={}",
            plain(a.balance),
            plain(a.available()),
            plain(a.limit),
            a.holds
        );
        if a.frozen {
            text.push_str(" frozen");
        }
        self.out.push(text);
        Ok(())
    }

    fn list_holds(&mut self, args: &[&str]) -> Result<()> {
        let name = Self::named(args)?;
        self.account(&name)?;
        let lines: Vec<String> = self
            .holds
            .iter()
            .filter(|(_, h)| h.account == name)
            .map(|(id, h)| format!("{name} hold {id} {}", plain(h.cents)))
            .collect();
        if lines.is_empty() {
            self.out.push(format!("{name} no holds"));
        }
        self.out.extend(lines);
        Ok(())
    }

    fn history(&mut self, args: &[&str]) -> Result<()> {
        arity(args, 2, 2)?;
        let name = parse_name(args[0])?;
        let count = parse_count(args[1])?;
        let account = self.account(name)?;
        let mut lines: Vec<String> = account
            .history
            .iter()
            .rev()
            .take(usize::try_from(count).unwrap_or(usize::MAX))
            .map(|e| format!("{name} {} {} {}", e.line, e.kind, signed(e.cents)))
            .collect();
        if lines.is_empty() {
            lines.push(format!("{name} no history"));
        }
        self.out.extend(lines);
        Ok(())
    }

    fn top(&mut self, args: &[&str]) -> Result<()> {
        arity(args, 1, 1)?;
        let count = parse_count(args[0])?;
        let mut ranked: Vec<(&String, &Account)> = self.accounts.iter().collect();
        // The map already iterates in name order, and the sort is stable.
        ranked.sort_by_key(|(_, a)| std::cmp::Reverse(a.balance));
        let lines: Vec<String> = ranked
            .iter()
            .take(usize::try_from(count).unwrap_or(usize::MAX))
            .enumerate()
            .map(|(i, (name, a))| format!("top {} {name} {}", i + 1, plain(a.balance)))
            .collect();
        self.out.extend(lines);
        Ok(())
    }

    fn finish(mut self) -> Vec<String> {
        let mut total = 0;
        let mut lines = Vec::new();
        for (name, account) in &self.accounts {
            lines.push(format!("{name} {}", plain(account.balance)));
            total += account.balance;
        }
        let held: i64 = self.holds.values().map(|h| h.cents).sum();
        lines.push(format!("holds {} {}", self.holds.len(), plain(held)));
        lines.push(format!("total {}", plain(total)));
        self.out.extend(lines);
        self.out
    }
}

fn main() {
    let mut input = String::new();
    io::stdin().read_to_string(&mut input).expect("stdin is readable UTF-8");
    let mut ledger = Ledger::new();
    // A final newline ends the last line rather than starting another.
    let body = input.strip_suffix('\n').unwrap_or(&input);
    if !input.is_empty() {
        for (i, text) in body.split('\n').enumerate() {
            ledger.run(i + 1, text);
        }
    }
    let stdout = io::stdout();
    let mut out = io::BufWriter::new(stdout.lock());
    for line in ledger.finish() {
        writeln!(out, "{line}").expect("stdout is writable");
    }
}
