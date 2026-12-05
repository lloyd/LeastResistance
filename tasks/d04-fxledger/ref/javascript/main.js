"use strict";

const fs = require("fs");

// Money is integer cents in plain numbers: balances stay far below 2^53. Only the
// product of an amount and a rate can pass it, so conversion works in BigInt.
const CAP = 10_000_000_000;
const MAX_SPLIT = 10;
const MAX_BASIS_POINTS = 1000;
const BASIS = 10_000;
const BASE = "USD";
// Rates are kept in millionths of a USD per unit.
const RATE_ONE = 1_000_000;
const MIN_RATE = 10_000;
const MAX_RATE = 100_000_000;

const NAME_RE = /^[a-z][a-z0-9_]{0,15}$/;
const AMOUNT_RE = /^(0|[1-9][0-9]{0,8})(?:\.([0-9]{2}))?$/;
const COUNT_RE = /^[1-9][0-9]{0,8}$/;
const BASIS_RE = /^(0|-?[1-9][0-9]{0,3})$/;
const CURRENCY_RE = /^[A-Z]{3}$/;
const RATE_RE = /^(0|[1-9][0-9]{0,2})(?:\.([0-9]{1,6}))?$/;

/** The command's shape is wrong; reported before anything else is checked. */
class BadCommand extends Error {
  constructor() {
    super("bad command");
  }
}

/** A well-formed command that cannot be carried out. */
class CommandError extends Error {}

/** Rounds num / den (den > 0) to the nearest integer, ties to even. */
function roundHalfEven(num, den) {
  // % follows the sign of num; shift to a floored quotient and a non-negative remainder.
  let r = num % den;
  if (r < 0) r += den;
  let q = (num - r) / den;
  if (2 * r > den || (2 * r === den && q % 2 !== 0)) q += 1;
  return q;
}

/** roundHalfEven for BigInt operands. */
function roundHalfEvenBig(num, den) {
  let r = num % den;
  if (r < 0n) r += den;
  let q = (num - r) / den;
  if (2n * r > den || (2n * r === den && q % 2n !== 0n)) q += 1n;
  return q;
}

function formatMoney(cents, signed = false) {
  const sign = cents < 0 ? "-" : signed && cents > 0 ? "+" : "";
  const abs = Math.abs(cents);
  return `${sign}${Math.floor(abs / 100)}.${String(abs % 100).padStart(2, "0")}`;
}

function parseName(text) {
  if (!NAME_RE.test(text)) throw new BadCommand();
  return text;
}

function parseAmount(text, allowZero = false) {
  const m = AMOUNT_RE.exec(text);
  if (!m) throw new BadCommand();
  const cents = Number(m[1]) * 100 + Number(m[2] ?? "0");
  if (cents > CAP || (cents === 0 && !allowZero)) throw new BadCommand();
  return cents;
}

function parseCurrency(text) {
  if (!CURRENCY_RE.test(text)) throw new BadCommand();
  return text;
}

function parseRate(text) {
  const m = RATE_RE.exec(text);
  if (!m) throw new BadCommand();
  // Parsed as digits, not as a float, so that the rate is exact.
  const rate = Number(m[1]) * RATE_ONE + Number((m[2] ?? "").padEnd(6, "0"));
  if (rate < MIN_RATE || rate > MAX_RATE) throw new BadCommand();
  return rate;
}

function parseCount(text) {
  if (!COUNT_RE.test(text)) throw new BadCommand();
  return Number(text);
}

function parseBasisPoints(text) {
  if (!BASIS_RE.test(text)) throw new BadCommand();
  const value = Number(text);
  if (Math.abs(value) > MAX_BASIS_POINTS) throw new BadCommand();
  return value;
}

function arity(args, low, high = low) {
  if (args.length < low || args.length > high) throw new BadCommand();
}

/** Byte order for the ASCII names used here. */
function byName(a, b) {
  if (a < b) return -1;
  return a > b ? 1 : 0;
}

class Entry {
  constructor(line, kind, cents) {
    this.line = line;
    this.kind = kind;
    this.cents = cents;
  }
}

class Hold {
  constructor(account, cents) {
    this.account = account;
    this.cents = cents;
  }
}

class Account {
  constructor(name, currency, limit) {
    this.name = name;
    this.currency = currency;
    this.limit = limit;
    this.balance = 0;
    this.held = 0;
    this.holds = 0;
    this.frozen = false;
    this.history = [];
  }

  /** What lines about the account end with: its currency, unless that is the base. */
  get suffix() {
    return this.currency === BASE ? "" : ` ${this.currency}`;
  }

  get available() {
    return this.balance - this.held;
  }

  checkActive() {
    if (this.frozen) throw new CommandError("account frozen");
  }

  checkDebit(cents) {
    if (this.available - cents < -this.limit) throw new CommandError("insufficient funds");
  }

  checkCredit(cents) {
    if (this.balance + cents > CAP) throw new CommandError("limit exceeded");
  }

  post(line, kind, cents) {
    this.balance += cents;
    this.history.push(new Entry(line, kind, cents));
  }
}

class Ledger {
  constructor() {
    this.accounts = new Map();
    // Map keeps insertion order and ids only grow, so iteration is in id order.
    this.holds = new Map();
    this.nextHold = 1;
    this.out = [];
    this.rates = new Map([[BASE, RATE_ONE]]);
  }

  convert(cents, from, to) {
    if (from === to) return cents;
    const product = BigInt(cents) * BigInt(this.rates.get(from));
    return Number(roundHalfEvenBig(product, BigInt(this.rates.get(to))));
  }

  totalIn(currency) {
    let total = 0;
    for (const account of this.accounts.values()) {
      total += this.convert(account.balance, account.currency, currency);
    }
    return total;
  }

  knownCurrency(currency) {
    if (!this.rates.has(currency)) throw new CommandError("unknown currency");
  }

  run(line, text) {
    const fields = text.split(/[ \t]+/).filter((f) => f !== "");
    if (fields.length === 0 || fields[0].startsWith("#")) return;
    const [name, ...args] = fields;
    // Own properties only: "toString" and friends are not commands.
    const handler = Object.hasOwn(COMMANDS, name) ? COMMANDS[name] : undefined;
    try {
      if (handler === undefined) throw new BadCommand();
      handler.call(this, line, args);
    } catch (err) {
      if (!(err instanceof BadCommand || err instanceof CommandError)) throw err;
      this.out.push(`error ${line}: ${err.message}`);
    }
  }

  account(name) {
    const account = this.accounts.get(name);
    if (account === undefined) throw new CommandError("unknown account");
    return account;
  }

  findHold(args) {
    arity(args, 1);
    const id = parseCount(args[0]);
    const hold = this.holds.get(id);
    if (hold === undefined) throw new CommandError("unknown hold");
    return [id, hold];
  }

  dropHold(id, hold) {
    const account = this.accounts.get(hold.account);
    account.held -= hold.cents;
    account.holds -= 1;
    this.holds.delete(id);
  }

  sortedAccounts() {
    return [...this.accounts.values()].sort((a, b) => byName(a.name, b.name));
  }

  addInterest(line, account, basisPoints) {
    const delta = roundHalfEven(account.balance * basisPoints, BASIS);
    if (Math.abs(account.balance + delta) > CAP) throw new CommandError("limit exceeded");
    if (delta !== 0) account.post(line, "interest", delta);
    this.out.push(`interest ${account.name} ${formatMoney(delta, true)}${account.suffix}`);
  }

  finish() {
    for (const account of this.sortedAccounts()) {
      this.out.push(`${account.name} ${formatMoney(account.balance)}${account.suffix}`);
    }
    let held = 0;
    for (const hold of this.holds.values()) {
      held += this.convert(hold.cents, this.accounts.get(hold.account).currency, BASE);
    }
    this.out.push(`holds ${this.holds.size} ${formatMoney(held)}`);
    this.out.push(`total ${formatMoney(this.totalIn(BASE))}`);
    return this.out;
  }
}

/** Each command runs with the ledger as this; it throws to fail. */
const COMMANDS = {
  open(line, args) {
    arity(args, 1, 3);
    const name = parseName(args[0]);
    let rest = args.slice(1);
    let currency = BASE;
    if (rest.length > 0 && CURRENCY_RE.test(rest[0])) [currency, ...rest] = rest;
    if (rest.length > 1) throw new BadCommand();
    const limit = rest.length === 1 ? parseAmount(rest[0], true) : 0;
    if (this.accounts.has(name)) throw new CommandError("account exists");
    this.knownCurrency(currency);
    this.accounts.set(name, new Account(name, currency, limit));
  },

  close(line, args) {
    arity(args, 1);
    const account = this.account(parseName(args[0]));
    if (account.balance !== 0) throw new CommandError("balance not zero");
    if (account.holds > 0) throw new CommandError("holds pending");
    this.accounts.delete(account.name);
  },

  deposit(line, args) {
    arity(args, 2);
    const name = parseName(args[0]);
    const cents = parseAmount(args[1]);
    const account = this.account(name);
    account.checkActive();
    account.checkCredit(cents);
    account.post(line, "deposit", cents);
  },

  withdraw(line, args) {
    arity(args, 2);
    const name = parseName(args[0]);
    const cents = parseAmount(args[1]);
    const account = this.account(name);
    account.checkActive();
    account.checkDebit(cents);
    account.post(line, "withdraw", -cents);
  },

  transfer(line, args) {
    arity(args, 3);
    const from = parseName(args[0]);
    const to = parseName(args[1]);
    const cents = parseAmount(args[2]);
    const source = this.account(from);
    const target = this.account(to);
    if (source === target) throw new CommandError("same account");
    source.checkActive();
    target.checkActive();
    source.checkDebit(cents);
    const received = this.convert(cents, source.currency, target.currency);
    if (received === 0) throw new CommandError("amount too small");
    target.checkCredit(received);
    source.post(line, "transfer", -cents);
    target.post(line, "transfer", received);
  },

  split(line, args) {
    arity(args, 3, MAX_SPLIT + 2);
    const from = parseName(args[0]);
    const cents = parseAmount(args[1]);
    const names = args.slice(2).map(parseName);
    const source = this.account(from);
    const targets = names.map((name) => this.account(name));
    if (names.includes(from)) throw new CommandError("same account");
    if (new Set(names).size !== names.length) throw new CommandError("duplicate account");
    for (const account of [source, ...targets]) account.checkActive();
    source.checkDebit(cents);
    const k = targets.length;
    const base = Math.floor(cents / k);
    const shares = targets.map((account, i) =>
      this.convert(base + (i < cents % k ? 1 : 0), source.currency, account.currency),
    );
    if (shares.includes(0)) throw new CommandError("amount too small");
    targets.forEach((account, i) => account.checkCredit(shares[i]));
    source.post(line, "split", -cents);
    targets.forEach((account, i) => account.post(line, "split", shares[i]));
  },

  interest(line, args) {
    arity(args, 2);
    const name = parseName(args[0]);
    const basisPoints = parseBasisPoints(args[1]);
    const account = this.account(name);
    account.checkActive();
    this.addInterest(line, account, basisPoints);
  },

  accrue(line, args) {
    arity(args, 1);
    const basisPoints = parseBasisPoints(args[0]);
    for (const account of this.sortedAccounts()) {
      if (account.frozen) continue;
      try {
        this.addInterest(line, account, basisPoints);
      } catch (err) {
        // An account whose balance would leave the range is skipped, not an error.
        if (!(err instanceof CommandError)) throw err;
      }
    }
  },

  hold(line, args) {
    arity(args, 2);
    const name = parseName(args[0]);
    const cents = parseAmount(args[1]);
    const account = this.account(name);
    account.checkActive();
    account.checkDebit(cents);
    account.held += cents;
    account.holds += 1;
    this.holds.set(this.nextHold, new Hold(name, cents));
    this.out.push(`hold ${this.nextHold}`);
    this.nextHold += 1;
  },

  release(line, args) {
    const [id, hold] = this.findHold(args);
    this.dropHold(id, hold);
  },

  capture(line, args) {
    const [id, hold] = this.findHold(args);
    const account = this.accounts.get(hold.account);
    account.checkActive();
    if (account.balance - hold.cents < -CAP) throw new CommandError("limit exceeded");
    this.dropHold(id, hold);
    account.post(line, "capture", -hold.cents);
  },

  limit(line, args) {
    arity(args, 2);
    const name = parseName(args[0]);
    const limit = parseAmount(args[1], true);
    this.account(name).limit = limit;
  },

  rename(line, args) {
    arity(args, 2);
    const from = parseName(args[0]);
    const to = parseName(args[1]);
    const account = this.account(from);
    if (this.accounts.has(to)) throw new CommandError("account exists");
    this.accounts.delete(from);
    account.name = to;
    this.accounts.set(to, account);
    // Holds name their account, so they must follow it.
    for (const hold of this.holds.values()) {
      if (hold.account === from) hold.account = to;
    }
  },

  freeze(line, args) {
    arity(args, 1);
    this.account(parseName(args[0])).frozen = true;
  },

  unfreeze(line, args) {
    arity(args, 1);
    this.account(parseName(args[0])).frozen = false;
  },

  show(line, args) {
    arity(args, 1);
    const a = this.account(parseName(args[0]));
    let text =
      `${a.name} balance=${formatMoney(a.balance)} available=${formatMoney(a.available)}` +
      ` limit=${formatMoney(a.limit)} holds=${a.holds}`;
    if (a.frozen) text += " frozen";
    this.out.push(text + a.suffix);
  },

  holds(line, args) {
    arity(args, 1);
    const account = this.account(parseName(args[0]));
    let any = false;
    for (const [id, hold] of this.holds) {
      if (hold.account !== account.name) continue;
      any = true;
      this.out.push(`${account.name} hold ${id} ${formatMoney(hold.cents)}${account.suffix}`);
    }
    if (!any) this.out.push(`${account.name} no holds`);
  },

  history(line, args) {
    arity(args, 2);
    const name = parseName(args[0]);
    const count = parseCount(args[1]);
    const account = this.account(name);
    if (account.history.length === 0) {
      this.out.push(`${name} no history`);
      return;
    }
    for (const entry of account.history.slice(-count).reverse()) {
      this.out.push(`${name} ${entry.line} ${entry.kind} ${formatMoney(entry.cents, true)}${account.suffix}`);
    }
  },

  top(line, args) {
    arity(args, 1);
    const count = parseCount(args[0]);
    // Array sort is stable, so sorting by name first breaks balance ties by name.
    const value = (account) => this.convert(account.balance, account.currency, BASE);
    const ranked = this.sortedAccounts().sort((a, b) => value(b) - value(a));
    ranked.slice(0, count).forEach((account, i) => {
      this.out.push(`top ${i + 1} ${account.name} ${formatMoney(account.balance)}${account.suffix}`);
    });
  },

  rate(line, args) {
    arity(args, 2);
    const currency = parseCurrency(args[0]);
    const rate = parseRate(args[1]);
    if (currency === BASE) throw new CommandError("base currency");
    this.rates.set(currency, rate);
  },

  report(line, args) {
    arity(args, 1);
    const currency = parseCurrency(args[0]);
    this.knownCurrency(currency);
    this.out.push(`report ${currency} ${formatMoney(this.totalIn(currency))}`);
  },
};

function main() {
  const lines = fs.readFileSync(0, "utf8").split("\n");
  // A final newline ends the last line rather than starting another.
  if (lines.length > 0 && lines[lines.length - 1] === "") lines.pop();
  const ledger = new Ledger();
  lines.forEach((text, i) => ledger.run(i + 1, text));
  process.stdout.write(ledger.finish().map((l) => l + "\n").join(""));
}

main();
