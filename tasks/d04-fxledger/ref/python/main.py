"""A ledger that replays account commands from stdin.

Money is held as integer cents throughout; nothing here touches floats.
"""

import re
import sys
from dataclasses import dataclass, field
from typing import Callable

CAP = 10**10
MAX_SPLIT = 10
MAX_BASIS_POINTS = 1000
BASIS = 10000
BASE = "USD"
# Rates are kept in millionths of a USD per unit.
RATE_ONE = 10**6
MIN_RATE, MAX_RATE = 10**4, 10**8

NAME_RE = re.compile(r"[a-z][a-z0-9_]{0,15}")
AMOUNT_RE = re.compile(r"(0|[1-9][0-9]{0,8})(?:\.([0-9]{2}))?")
COUNT_RE = re.compile(r"[1-9][0-9]{0,8}")
BASIS_RE = re.compile(r"0|-?[1-9][0-9]{0,3}")
CURRENCY_RE = re.compile(r"[A-Z]{3}")
RATE_RE = re.compile(r"(0|[1-9][0-9]{0,2})(?:\.([0-9]{1,6}))?")
FIELD_SEP = re.compile(r"[ \t]+")


class BadCommand(Exception):
    """The command's shape is wrong; reported before anything else is checked."""


class CommandError(Exception):
    """A well-formed command that cannot be carried out."""


def round_half_even(numerator: int, denominator: int) -> int:
    """Rounds numerator / denominator (denominator > 0) to the nearest integer, ties to even."""
    # divmod floors, so the remainder is never negative, whatever the sign.
    quotient, remainder = divmod(numerator, denominator)
    twice = 2 * remainder
    if twice > denominator or (twice == denominator and quotient % 2 == 1):
        quotient += 1
    return quotient


def format_money(cents: int, signed: bool = False) -> str:
    sign = "-" if cents < 0 else "+" if signed and cents > 0 else ""
    whole, part = divmod(abs(cents), 100)
    return f"{sign}{whole}.{part:02d}"


def parse_name(text: str) -> str:
    if not NAME_RE.fullmatch(text):
        raise BadCommand
    return text


def parse_amount(text: str, allow_zero: bool = False) -> int:
    match = AMOUNT_RE.fullmatch(text)
    if not match:
        raise BadCommand
    cents = int(match.group(1)) * 100 + int(match.group(2) or "0")
    if cents > CAP or (cents == 0 and not allow_zero):
        raise BadCommand
    return cents


def parse_count(text: str) -> int:
    if not COUNT_RE.fullmatch(text):
        raise BadCommand
    return int(text)


def parse_currency(text: str) -> str:
    if not CURRENCY_RE.fullmatch(text):
        raise BadCommand
    return text


def parse_rate(text: str) -> int:
    match = RATE_RE.fullmatch(text)
    if not match:
        raise BadCommand
    value = int(match.group(1)) * RATE_ONE + int((match.group(2) or "").ljust(6, "0"))
    if not MIN_RATE <= value <= MAX_RATE:
        raise BadCommand
    return value


def parse_basis_points(text: str) -> int:
    if not BASIS_RE.fullmatch(text):
        raise BadCommand
    value = int(text)
    if abs(value) > MAX_BASIS_POINTS:
        raise BadCommand
    return value


@dataclass
class Entry:
    line: int
    kind: str
    cents: int


@dataclass
class Account:
    name: str
    currency: str
    limit: int
    balance: int = 0
    held: int = 0
    holds: int = 0
    frozen: bool = False
    history: list[Entry] = field(default_factory=list)

    @property
    def suffix(self) -> str:
        return "" if self.currency == BASE else f" {self.currency}"

    @property
    def available(self) -> int:
        return self.balance - self.held

    def check_active(self) -> None:
        if self.frozen:
            raise CommandError("account frozen")

    def check_debit(self, cents: int) -> None:
        if self.available - cents < -self.limit:
            raise CommandError("insufficient funds")

    def check_credit(self, cents: int) -> None:
        if self.balance + cents > CAP:
            raise CommandError("limit exceeded")

    def post(self, line: int, kind: str, cents: int) -> None:
        self.balance += cents
        self.history.append(Entry(line, kind, cents))


@dataclass
class Hold:
    account: str
    cents: int


class Ledger:
    def __init__(self) -> None:
        self.accounts: dict[str, Account] = {}
        self.holds: dict[int, Hold] = {}
        self.rates: dict[str, int] = {BASE: RATE_ONE}
        self.next_hold = 1
        self.out: list[str] = []
        self.current = ""
        self.commands: dict[str, Callable[[int, list[str]], None]] = {
            "open": self.open,
            "close": self.close,
            "deposit": self.deposit,
            "withdraw": self.withdraw,
            "transfer": self.transfer,
            "split": self.split,
            "interest": self.interest,
            "accrue": self.accrue,
            "hold": self.hold,
            "release": self.release,
            "capture": self.capture,
            "limit": self.limit,
            "rename": self.rename,
            "top": self.top,
            "holds": self.list_holds,
            "rate": self.rate,
            "report": self.report,
            "freeze": self.freeze,
            "unfreeze": self.freeze,
            "show": self.show,
            "history": self.history,
        }

    def run(self, line: int, text: str) -> None:
        fields = FIELD_SEP.split(text.strip(" \t"))
        if fields == [""] or fields[0].startswith("#"):
            return
        command = self.commands.get(fields[0])
        try:
            if command is None:
                raise BadCommand
            self.current = fields[0]
            command(line, fields[1:])
        except BadCommand:
            self.out.append(f"error {line}: bad command")
        except CommandError as err:
            self.out.append(f"error {line}: {err}")

    def account(self, name: str) -> Account:
        try:
            return self.accounts[name]
        except KeyError:
            raise CommandError("unknown account") from None

    def convert(self, cents: int, source: str, target: str) -> int:
        if source == target:
            return cents
        return round_half_even(cents * self.rates[source], self.rates[target])

    def known_currency(self, currency: str) -> None:
        if currency not in self.rates:
            raise CommandError("unknown currency")

    def find_hold(self, hold_id: int) -> Hold:
        try:
            return self.holds[hold_id]
        except KeyError:
            raise CommandError("unknown hold") from None

    @staticmethod
    def arity(args: list[str], low: int, high: int | None = None) -> None:
        if not low <= len(args) <= (low if high is None else high):
            raise BadCommand

    def open(self, line: int, args: list[str]) -> None:
        self.arity(args, 1, 3)
        name, rest = parse_name(args[0]), args[1:]
        currency = BASE
        if rest and CURRENCY_RE.fullmatch(rest[0]):
            currency, rest = rest[0], rest[1:]
        if len(rest) > 1:
            raise BadCommand
        limit = parse_amount(rest[0], allow_zero=True) if rest else 0
        if name in self.accounts:
            raise CommandError("account exists")
        self.known_currency(currency)
        self.accounts[name] = Account(name, currency, limit)

    def close(self, line: int, args: list[str]) -> None:
        self.arity(args, 1)
        account = self.account(parse_name(args[0]))
        if account.balance != 0:
            raise CommandError("balance not zero")
        if account.holds:
            raise CommandError("holds pending")
        del self.accounts[account.name]

    def deposit(self, line: int, args: list[str]) -> None:
        self.arity(args, 2)
        name, cents = parse_name(args[0]), parse_amount(args[1])
        account = self.account(name)
        account.check_active()
        account.check_credit(cents)
        account.post(line, "deposit", cents)

    def withdraw(self, line: int, args: list[str]) -> None:
        self.arity(args, 2)
        name, cents = parse_name(args[0]), parse_amount(args[1])
        account = self.account(name)
        account.check_active()
        account.check_debit(cents)
        account.post(line, "withdraw", -cents)

    def transfer(self, line: int, args: list[str]) -> None:
        self.arity(args, 3)
        source_name, target_name = parse_name(args[0]), parse_name(args[1])
        cents = parse_amount(args[2])
        source, target = self.account(source_name), self.account(target_name)
        if source is target:
            raise CommandError("same account")
        source.check_active()
        target.check_active()
        source.check_debit(cents)
        received = self.convert(cents, source.currency, target.currency)
        if received == 0:
            raise CommandError("amount too small")
        target.check_credit(received)
        source.post(line, "transfer", -cents)
        target.post(line, "transfer", received)

    def split(self, line: int, args: list[str]) -> None:
        self.arity(args, 3, MAX_SPLIT + 2)
        source_name, cents = parse_name(args[0]), parse_amount(args[1])
        target_names = [parse_name(arg) for arg in args[2:]]
        source = self.account(source_name)
        targets = [self.account(name) for name in target_names]
        if source_name in target_names:
            raise CommandError("same account")
        if len(set(target_names)) != len(target_names):
            raise CommandError("duplicate account")
        for account in [source, *targets]:
            account.check_active()
        source.check_debit(cents)
        share, extra = divmod(cents, len(targets))
        shares = [
            self.convert(share + (1 if i < extra else 0), source.currency, account.currency)
            for i, account in enumerate(targets)
        ]
        if min(shares) == 0:
            raise CommandError("amount too small")
        for account, amount in zip(targets, shares):
            account.check_credit(amount)
        source.post(line, "split", -cents)
        for account, amount in zip(targets, shares):
            account.post(line, "split", amount)

    def interest(self, line: int, args: list[str]) -> None:
        self.arity(args, 2)
        name, basis_points = parse_name(args[0]), parse_basis_points(args[1])
        account = self.account(name)
        account.check_active()
        self.add_interest(line, account, basis_points)

    def accrue(self, line: int, args: list[str]) -> None:
        self.arity(args, 1)
        basis_points = parse_basis_points(args[0])
        for name in sorted(self.accounts):
            account = self.accounts[name]
            if account.frozen:
                continue
            try:
                self.add_interest(line, account, basis_points)
            except CommandError:
                continue

    def add_interest(self, line: int, account: Account, basis_points: int) -> None:
        delta = round_half_even(account.balance * basis_points, BASIS)
        if abs(account.balance + delta) > CAP:
            raise CommandError("limit exceeded")
        if delta:
            account.post(line, "interest", delta)
        self.out.append(f"interest {account.name} {format_money(delta, signed=True)}{account.suffix}")

    def hold(self, line: int, args: list[str]) -> None:
        self.arity(args, 2)
        name, cents = parse_name(args[0]), parse_amount(args[1])
        account = self.account(name)
        account.check_active()
        account.check_debit(cents)
        account.held += cents
        account.holds += 1
        self.holds[self.next_hold] = Hold(name, cents)
        self.out.append(f"hold {self.next_hold}")
        self.next_hold += 1

    def release(self, line: int, args: list[str]) -> None:
        self.arity(args, 1)
        hold_id = parse_count(args[0])
        hold = self.find_hold(hold_id)
        self.drop_hold(hold_id, hold)

    def capture(self, line: int, args: list[str]) -> None:
        self.arity(args, 1)
        hold_id = parse_count(args[0])
        hold = self.find_hold(hold_id)
        account = self.accounts[hold.account]
        account.check_active()
        if account.balance - hold.cents < -CAP:
            raise CommandError("limit exceeded")
        self.drop_hold(hold_id, hold)
        account.post(line, "capture", -hold.cents)

    def drop_hold(self, hold_id: int, hold: Hold) -> None:
        account = self.accounts[hold.account]
        account.held -= hold.cents
        account.holds -= 1
        del self.holds[hold_id]

    def limit(self, line: int, args: list[str]) -> None:
        self.arity(args, 2)
        name, limit = parse_name(args[0]), parse_amount(args[1], allow_zero=True)
        self.account(name).limit = limit

    def rename(self, line: int, args: list[str]) -> None:
        self.arity(args, 2)
        old, new = parse_name(args[0]), parse_name(args[1])
        account = self.account(old)
        if new in self.accounts:
            raise CommandError("account exists")
        del self.accounts[old]
        account.name = new
        self.accounts[new] = account
        # Holds name their account, so they must follow it.
        for hold in self.holds.values():
            if hold.account == old:
                hold.account = new

    def list_holds(self, line: int, args: list[str]) -> None:
        self.arity(args, 1)
        account = self.account(parse_name(args[0]))
        # Dicts keep insertion order and ids only grow, so this is id order.
        mine = [(hold_id, hold) for hold_id, hold in self.holds.items() if hold.account == account.name]
        if not mine:
            self.out.append(f"{account.name} no holds")
        for hold_id, hold in mine:
            self.out.append(f"{account.name} hold {hold_id} {format_money(hold.cents)}{account.suffix}")

    def top(self, line: int, args: list[str]) -> None:
        self.arity(args, 1)
        count = parse_count(args[0])
        ranked = sorted(
            self.accounts.values(),
            key=lambda account: (-self.convert(account.balance, account.currency, BASE), account.name),
        )
        for rank, account in enumerate(ranked[:count], 1):
            self.out.append(f"top {rank} {account.name} {format_money(account.balance)}{account.suffix}")

    def freeze(self, line: int, args: list[str]) -> None:
        self.arity(args, 1)
        self.account(parse_name(args[0])).frozen = self.current == "freeze"

    def show(self, line: int, args: list[str]) -> None:
        self.arity(args, 1)
        account = self.account(parse_name(args[0]))
        text = (
            f"{account.name} balance={format_money(account.balance)}"
            f" available={format_money(account.available)}"
            f" limit={format_money(account.limit)} holds={account.holds}"
        )
        if account.frozen:
            text += " frozen"
        self.out.append(text + account.suffix)

    def history(self, line: int, args: list[str]) -> None:
        self.arity(args, 2)
        name, count = parse_name(args[0]), parse_count(args[1])
        account = self.account(name)
        if not account.history:
            self.out.append(f"{name} no history")
            return
        for entry in reversed(account.history[-count:]):
            self.out.append(
                f"{name} {entry.line} {entry.kind} {format_money(entry.cents, signed=True)}{account.suffix}"
            )

    def rate(self, line: int, args: list[str]) -> None:
        self.arity(args, 2)
        currency, rate = parse_currency(args[0]), parse_rate(args[1])
        if currency == BASE:
            raise CommandError("base currency")
        self.rates[currency] = rate

    def report(self, line: int, args: list[str]) -> None:
        self.arity(args, 1)
        currency = parse_currency(args[0])
        self.known_currency(currency)
        total = self.total_in(currency)
        self.out.append(f"report {currency} {format_money(total)}")

    def total_in(self, currency: str) -> int:
        return sum(self.convert(a.balance, a.currency, currency) for a in self.accounts.values())

    def finish(self) -> list[str]:
        for name in sorted(self.accounts):
            account = self.accounts[name]
            self.out.append(f"{name} {format_money(account.balance)}{account.suffix}")
        held = sum(
            self.convert(hold.cents, self.accounts[hold.account].currency, BASE) for hold in self.holds.values()
        )
        self.out.append(f"holds {len(self.holds)} {format_money(held)}")
        total = self.total_in(BASE)
        self.out.append(f"total {format_money(total)}")
        return self.out


def main() -> None:
    data = sys.stdin.buffer.read().decode()
    lines = data.split("\n")
    # A final newline ends the last line rather than starting another.
    if lines and lines[-1] == "":
        lines.pop()
    ledger = Ledger()
    for number, text in enumerate(lines, 1):
        ledger.run(number, text)
    sys.stdout.write("".join(line + "\n" for line in ledger.finish()))


if __name__ == "__main__":
    main()
