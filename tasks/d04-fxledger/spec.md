# Give a ledger accounts in several currencies

Your workspace already holds a working program: a ledger that replays a script of account commands, prints what the script asks to see and ends with every account's balance. All its accounts are in one currency. Change it as described under **The change**. Everything the program does now and the change does not touch must keep working exactly as it does: hidden tests check old behaviour as well as new.

## What the program does now

stdin is split into lines at `\n` and numbered from 1. A line that is blank (only spaces and tabs) or whose first field starts with `#` is ignored. Every other line is a command: fields separated by one or more spaces or tabs, with leading and trailing spaces and tabs allowed. The commands run in order.

### Values

- **Money** is kept as an integer number of cents. An amount is written `D` or `D.CC`: `D` is `0` or 1 to 9 digits without a leading zero, `CC` exactly two digits. Its value must be at most `CAP = 100000000.00` (10^10 cents). Amounts are printed as an optional `-`, the whole units, `.` and exactly two digits of cents, as in `-0.05` and `1234.50`. Where this spec says *signed*, a positive amount gets a leading `+` (zero gets no sign).
- An **account name** is a lowercase letter followed by 0 to 15 lowercase letters, digits and `_`.
- A **hold id** and a **count** are 1 to 9 digits without a leading zero.
- **Basis points** are `0` or an optional `-` followed by 1 to 4 digits without a leading zero, with absolute value at most 1000.
- **Rounding** to a whole cent is always half to even: the exact quotient is rounded to the nearest integer, and an exact half goes to the even neighbour. This applies to negative quotients too: `-2.5` rounds to `-2`, `-3.5` to `-4`, `-2.6` to `-3`.

### Accounts

An account has a balance (starts at 0), an overdraft limit `L ≥ 0`, a frozen flag (starts clear), a set of holds and a history. Its **held** amount is the sum of its holds, and its **available** amount is `balance - held`. A **debit** of `x` is allowed only if `available - x ≥ -L`, otherwise it fails with `insufficient funds`.

### Commands

When a command fails, it prints `error <line number>: <message>` and changes nothing. A command with the wrong number of fields, an unknown name, or a field that is not of the form required (including amounts that must be positive but are `0`) fails with `bad command`; that check comes first. The other messages are checked in the order listed for each command, and the first that applies is printed. `unknown account` means a named account does not exist; with several names they are checked in the order written.

| Command | Effect | Errors, in order |
|---|---|---|
| `open A [L]` | open account `A` with limit `L` (an amount, may be `0`; default 0) | `account exists` |
| `close A` | remove `A` with its history | `unknown account`, `balance not zero`, `holds pending` (A has holds) |
| `deposit A X` | add `X > 0` to the balance | `unknown account`, `account frozen`, `limit exceeded` (new balance `> CAP`) |
| `withdraw A X` | debit `X > 0` | `unknown account`, `account frozen`, `insufficient funds` |
| `transfer A B X` | debit `X > 0` from `A`, add it to `B` | `unknown account`, `same account` (`A = B`), `account frozen` (A or B), `insufficient funds`, `limit exceeded` (B's new balance `> CAP`) |
| `split A X B1 ... Bk` | `1 ≤ k ≤ 10`; debit `X > 0` from `A` and give share `i` to `Bi`, where every share is `X div k` cents and the first `X mod k` shares get one cent more | `unknown account`, `same account` (A is among the B's), `duplicate account` (a B is named twice), `account frozen` (A or any B), `insufficient funds`, `amount too small` (`X < k` cents), `limit exceeded` (any B's new balance `> CAP`) |
| `interest A P` | add `round(balance * P / 10000)` to the balance, and print `interest A <that amount, signed>` | `unknown account`, `account frozen`, `limit exceeded` (absolute value of the new balance `> CAP`) |
| `accrue P` | for each open account in byte order of names, unless it is frozen or the new balance would be out of range as for `interest`: do what `interest A P` does (the history kind is `interest`) | none |
| `hold A X` | add a hold of `X > 0` to `A` (a debit check, but the balance does not change) and print `hold <id>`; ids count from 1 over the whole script and are never reused | `unknown account`, `account frozen`, `insufficient funds` |
| `release H` | remove hold `H` | `unknown hold` |
| `capture H` | remove hold `H` and subtract its amount from the balance of its account | `unknown hold`, `account frozen`, `limit exceeded` (new balance `< -CAP`) |
| `limit A L` | set A's limit to `L` (an amount, may be `0`); nothing is re-checked | `unknown account` |
| `rename A B` | the account `A` is from now on called `B`, with its balance, limit, flag, holds and history | `unknown account`, `account exists` (`B` is open, also when `B = A`) |
| `freeze A`, `unfreeze A` | set or clear the frozen flag | `unknown account` |
| `show A` | print `A balance=<b> available=<a> limit=<L> holds=<number of holds>`, followed by ` frozen` if frozen | `unknown account` |
| `history A N` | print the newest `N` history entries of `A`, newest first, each as `A <line number> <kind> <signed amount>`; if it has none, print `A no history` | `unknown account` |
| `holds A` | print A's holds in increasing id order, each as `A hold <id> <amount>`; if it has none, print `A no holds` | `unknown account` |
| `top N` | rank the open accounts by balance, highest first, equal balances in byte order of names, and print the first `N` (or all, if fewer) as `top <rank> A <balance>`, ranks counting from 1 | none |

History entries are added, with the command's line number and its name as the kind, by: `deposit` (+X), `withdraw` (-X), `transfer` (-X for A, +X for B), `split` (-X for A, + its share for each B), `interest` (the added amount, only when it is not zero) and `capture` (minus the hold's amount).

After the last line the program prints, for each open account in byte order of names, `A <balance>`, then `holds <number of holds> <sum of their amounts>`, and then `total <sum of all balances>`.

## The change

Accounts get currencies. The ledger's base currency is `USD`. A **currency code** is three uppercase letters. Each currency other than `USD` gets a rate, the value of one unit in `USD`, from the new command `rate`; `USD` always has rate `1`. A rate is written `D` or `D.F`, with `D` being `0` or 1 to 3 digits without a leading zero and `F` 1 to 6 digits; it is kept exactly, in millionths, and must be from `0.01` to `100` inclusive (otherwise `bad command`).

**Converting** `x` cents from currency `C` to currency `T` gives `x` when `C = T`, and otherwise `round(x * rate(C) / rate(T))` with the rates in force at that moment, rounded half to even as above. Every intermediate value fits in a signed 64-bit integer, but not always in 53 bits.

Changes to the commands:

| Command | Change |
|---|---|
| `rate C R` | new: set the rate of `C` to `R`; later conversions use it. Errors: `base currency` (`C` is `USD`). |
| `open A [C] [L]` | a currency code may come after the name; the account is in currency `C` (default `USD`) and its limit is in `C`. A new error comes after `account exists`: `unknown currency` (`C` has no rate yet). |
| `transfer A B X` | `X` is in A's currency; `B` receives `X` converted from A's currency to B's, and its history entry has that amount. A new error comes right before `limit exceeded`: `amount too small` (the converted amount is 0). |
| `split A X B1 ... Bk` | each share is converted from A's currency to `Bi`'s currency before it is added (and the `Bi` history entry has the converted amount); `amount too small` also applies when any converted share is 0. |
| `top N` | accounts are ranked by their balances converted to `USD`, equal converted balances in byte order of names; each line still shows the account's own balance. |
| `report C` | new: print `report C <sum over all open accounts of their balances, each converted to C>`. Errors: `unknown currency`. |

All other amounts (deposit, withdraw, hold, limit, interest) are in the account's own currency. Every line that prints an amount of an account not in `USD`, that is the lines of `interest` (also from `accrue`), `show`, `history`, `holds` and `top` and the final account lines, ends with a space and the account's currency code. The final `holds` line sums the hold amounts each converted from its account's currency to `USD`, and the final `total` line sums all balances, each converted to `USD`.

## Examples

### Example 1

Input:
```
open alice 50.00
open bob
deposit alice 100.00
withdraw alice 160.00
transfer alice bob 30.25
hold alice 100.00
interest alice -125
show alice
split bob 0.03 alice carol
open carol
split bob 0.05 alice carol
history alice 3
capture 1
close bob
withdraw bob 30.20
close bob
```

Output:
```
error 4: insufficient funds
hold 1
interest alice -0.87
alice balance=68.88 available=-31.12 limit=50.00 holds=1
error 9: unknown account
alice 11 split +0.03
alice 7 interest -0.87
alice 5 transfer -30.25
error 14: balance not zero
alice -31.09
carol 0.02
holds 0 0.00
total -31.07
```

### Example 2

Input:
```
rate EUR 1.25
open alice
open bruno EUR 10
deposit alice 99.99
transfer alice bruno 10.01
interest bruno 50
hold bruno 2.50
show bruno
rate EUR 0.8
top 5
report EUR
report GBP
```

Output:
```
interest bruno +0.04 EUR
hold 1
bruno balance=8.05 available=5.55 limit=10.00 holds=1 EUR
top 1 alice 89.98
top 2 bruno 8.05 EUR
report EUR 120.53
error 12: unknown currency
alice 89.98
bruno 8.05 EUR
holds 1 2.00
total 96.42
```

### Example 3

Input:
```
rate USD 1.0
open kim JPY
rate JPY 0.01
open kim JPY
open lee CHF
rate CHF 0.909091
open lee CHF
deposit kim 1.00
transfer kim lee 0.45
transfer kim lee 0.55
split kim 0.10 lee lee
rate CHF 100
transfer lee kim 0.01
history lee 5
```

Output:
```
error 1: base currency
error 2: unknown currency
error 5: unknown currency
error 9: amount too small
error 11: duplicate account
lee 13 transfer -0.01 CHF
lee 10 transfer +0.01 CHF
kim 100.45 JPY
lee 0.00 CHF
holds 0 0.00
total 1.00
```
