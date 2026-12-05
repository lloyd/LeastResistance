"""parcelpost: a shipping service with a tracking state machine. See parcelpost.md."""
import re

_FIXTURE = "parcelpost_fixture.txt"
_STATE = "parcelpost_state.txt"
_ACCOUNT = re.compile(r"[a-z0-9_]{1,16}")
_PLACE = re.compile(r"[a-z0-9_]{1,16}")
_CARRIER = re.compile(r"[a-z]{1,16}")
_CITY = re.compile(r"[a-z]{1,20}")
_DIGITS = re.compile(r"[0-9]*")
_TRACKING = re.compile(r"[A-Z]{1,16}[0-9]{6,9}")
_ID = re.compile(r"[1-9][0-9]{0,8}")
_STATUSES = ("created", "labeled", "in_transit", "out_for_delivery", "delivered", "held", "lost", "cancelled")
_SCANS = {
    ("accept", "labeled"): "in_transit",
    ("arrive", "in_transit"): "in_transit",
    ("depart", "in_transit"): "in_transit",
    ("out", "in_transit"): "out_for_delivery",
    ("miss", "out_for_delivery"): "in_transit",
    ("deliver", "out_for_delivery"): "delivered",
    ("lose", "in_transit"): "lost",
}
_CODES = {code for code, _ in _SCANS}
_MAX_AMOUNT = 1000000000


class Error(Exception):
    kind = "error"


class Invalid(Error):
    kind = "invalid"


class NotFound(Error):
    kind = "not_found"


class Conflict(Error):
    kind = "conflict"


class Denied(Error):
    kind = "denied"


class BadAddress(Error):
    kind = "bad_address"


class Unavailable(Error):
    kind = "unavailable"


class Expired(Error):
    kind = "expired"


class Insufficient(Error):
    kind = "insufficient"


class Retryable(Error):
    kind = "retryable"


class Illegal(Error):
    kind = "illegal"


def _num(s):
    return int(s[1:]) if s not in ("-", "") else 0


def _ref(letter, n):
    return f"{letter}{n}" if n else "-"


class Client:
    def __init__(self, text, save):
        self._save_to = save
        self._calls = 0
        self._ttl, self._seq, self._qseq = 5, 0, 0
        self._countries, self._carriers, self._rates = {}, {}, {}
        self._fails, self._tries = set(), {}
        self._accounts, self._addresses, self._parcels = {}, {}, {}
        self._labels, self._pickups, self._quotes = {}, {}, {}
        acct = parcel = pickup = None
        for line in text.splitlines():
            f = line.split()
            if not f:
                continue
            op = f[0]
            if op == "ttl":
                self._ttl = int(f[1])
            elif op == "seq":
                self._seq = int(f[1])
            elif op == "country":
                self._countries[f[1]] = (int(f[2]), int(f[3]))
            elif op == "carrier":
                self._carriers[f[1]] = f[2] == "up"
            elif op == "rate":
                self._rates[(f[1], f[2], int(f[3]))] = (int(f[4]), int(f[5]))
            elif op == "fail":
                self._fails.add((f[1], f[2], int(f[3])))
            elif op == "tries":
                self._tries[(f[1], f[2])] = int(f[3])
            elif op == "account":
                acct = {"balance": int(f[2]), "status": f[3], "ledger": []}
                self._accounts[f[1]] = acct
            elif op == "ledger":
                acct["ledger"].append((int(f[1]), f[2]))
            elif op == "address":
                self._addresses[_num(f[1])] = {"account": f[2], "country": f[3], "postal": f[4], "city": f[5]}
            elif op == "parcel":
                parcel = {"account": f[2], "status": f[3], "weight": int(f[4]), "size": (int(f[5]), int(f[6]), int(f[7])),
                          "from": _num(f[8]), "to": _num(f[9]), "origin": _num(f[10]), "prev": f[11], "reason": f[12],
                          "events": []}
                self._parcels[_num(f[1])] = parcel
            elif op == "event":
                parcel["events"].append((f[1], f[2]))
            elif op == "label":
                self._labels[_num(f[1])] = {"parcel": _num(f[2]), "carrier": f[3], "service": f[4], "price": int(f[5]),
                                            "status": f[6]}
            elif op == "pickup":
                pickup = {"account": f[2], "address": _num(f[3]), "day": int(f[4]), "status": f[5], "members": []}
                self._pickups[_num(f[1])] = pickup
            elif op == "member":
                pickup["members"].append(_num(f[1]))

    def _dump(self):
        out = [f"ttl {self._ttl}", f"seq {self._seq}"]
        for cc in sorted(self._countries):
            digits, zone = self._countries[cc]
            out.append(f"country {cc} {digits} {zone}")
        for name in sorted(self._carriers):
            out.append(f"carrier {name} {'up' if self._carriers[name] else 'down'}")
        for (carrier, service, zone) in sorted(self._rates):
            base, per_kg = self._rates[(carrier, service, zone)]
            out.append(f"rate {carrier} {service} {zone} {base} {per_kg}")
        for op, account, n in sorted(self._fails):
            out.append(f"fail {op} {account} {n}")
        for op, account in sorted(self._tries):
            out.append(f"tries {op} {account} {self._tries[(op, account)]}")
        for name in sorted(self._accounts):
            a = self._accounts[name]
            out.append(f"account {name} {a['balance']} {a['status']}")
            out.extend(f"ledger {amount} {memo}" for amount, memo in a["ledger"])
        for n in sorted(self._addresses):
            a = self._addresses[n]
            out.append(f"address A{n} {a['account']} {a['country']} {a['postal']} {a['city']}")
        for n in sorted(self._parcels):
            p = self._parcels[n]
            length, width, height = p["size"]
            out.append(f"parcel P{n} {p['account']} {p['status']} {p['weight']} {length} {width} {height} "
                       f"{_ref('A', p['from'])} {_ref('A', p['to'])} {_ref('P', p['origin'])} {p['prev']} {p['reason']}")
            out.extend(f"event {code} {place}" for code, place in p["events"])
        for n in sorted(self._labels):
            lb = self._labels[n]
            out.append(f"label L{n} P{lb['parcel']} {lb['carrier']} {lb['service']} {lb['price']} {lb['status']}")
        for n in sorted(self._pickups):
            k = self._pickups[n]
            out.append(f"pickup K{n} {k['account']} A{k['address']} {k['day']} {k['status']}")
            out.extend(f"member P{m}" for m in k["members"])
        return "".join(line + "\n" for line in out)

    def _run(self, fn):
        self._calls += 1
        try:
            return fn()
        finally:
            if self._save_to:
                with open(self._save_to, "w") as f:
                    f.write(self._dump() + f"calls {self._calls}\n")

    # Argument checks: each raises Invalid for a malformed argument.

    @staticmethod
    def _name(s, pattern=_ACCOUNT):
        if not isinstance(s, str) or not pattern.fullmatch(s):
            raise Invalid(f"bad name {s!r}")
        return s

    @staticmethod
    def _id(s, letter):
        if not isinstance(s, str) or len(s) < 2 or s[0] != letter or not _ID.fullmatch(s[1:]):
            raise Invalid(f"bad identifier {s!r}")
        return int(s[1:])

    @staticmethod
    def _int(v, lo, hi=None):
        if not isinstance(v, int) or isinstance(v, bool) or v < lo or (hi is not None and v > hi):
            raise Invalid(f"bad number {v!r}")
        return v

    @staticmethod
    def _status_filter(s):
        if not isinstance(s, str) or (s != "" and s not in _STATUSES):
            raise Invalid(f"bad status {s!r}")
        return s

    # Lookups: each raises NotFound for a missing record.

    def _account(self, name):
        if name not in self._accounts:
            raise NotFound(f"no account {name}")
        return self._accounts[name]

    @staticmethod
    def _get(table, n, what):
        if n not in table:
            raise NotFound(f"no {what} {n}")
        return table[n]

    def _carrier(self, name):
        if name not in self._carriers:
            raise NotFound(f"no carrier {name}")
        return self._carriers[name]

    def _quote(self, n):
        q = self._get(self._quotes, n, "quote")
        if self._expired(q):
            raise Expired(f"quote Q{n} expired")
        return q

    def _expired(self, q):
        return self._calls - q["made"] > self._ttl or self._billable(self._parcels[q["parcel"]]) != q["weight"]

    @staticmethod
    def _billable(p):
        length, width, height = p["size"]
        return max(p["weight"], (length * width * height + 4) // 5)

    def _zone(self, n):
        return self._countries[self._addresses[n]["country"]][1]

    def _validate(self, country, postal, city):
        if not isinstance(country, str) or country not in self._countries:
            raise BadAddress(f"unknown country {country!r}")
        digits = self._countries[country][0]
        if not isinstance(postal, str) or len(postal) != digits or not _DIGITS.fullmatch(postal):
            raise BadAddress(f"bad postal code {postal!r}")
        if not isinstance(city, str) or not _CITY.fullmatch(city):
            raise BadAddress(f"bad city {city!r}")
        return self._countries[country][1]

    def _attempt(self, op, account):
        key = (op, account)
        self._tries[key] = self._tries.get(key, 0) + 1
        if (op, account, self._tries[key]) in self._fails:
            raise Retryable(f"{op} attempt {self._tries[key]} for {account} failed")

    def _open_pickup_of(self, parcel):
        for n in sorted(self._pickups):
            k = self._pickups[n]
            if k["status"] == "open" and parcel in k["members"]:
                return n
        return 0

    def _new_id(self):
        self._seq += 1
        return self._seq

    def _live_label_of(self, parcel):
        for n in sorted(self._labels):
            if self._labels[n]["parcel"] == parcel and self._labels[n]["status"] == "active":
                return n
        return 0

    def _page(self, items, offset, limit):
        return items[offset:offset + limit]

    # Accounts

    def @@pp_open_account(self, «account»):
        def go():
            self._name(account)
            if account in self._accounts:
                raise Conflict(f"account {account} exists")
            self._accounts[account] = {"balance": 0, "status": "open", "ledger": []}
        return self._run(go)

    def @@pp_close_account(self, «account»):
        def go():
            a = self._account(self._name(account))
            if a["status"] == "closed":
                raise Conflict(f"account {account} is closed")
            if a["balance"] != 0:
                raise Conflict(f"account {account} has funds")
            a["status"] = "closed"
        return self._run(go)

    def @@pp_balance(self, «account»):
        return self._run(lambda: self._account(self._name(account))["balance"])

    def @@pp_account_status(self, «account»):
        return self._run(lambda: self._account(self._name(account))["status"])

    def @@pp_deposit(self, «account, amount»):
        def go():
            self._name(account)
            self._int(amount, 1, _MAX_AMOUNT)
            a = self._account(account)
            if a["status"] == "closed":
                raise Denied(f"account {account} is closed")
            a["balance"] += amount
            a["ledger"].append((amount, "deposit"))
            return a["balance"]
        return self._run(go)

    def @@pp_withdraw(self, «account, amount»):
        def go():
            self._name(account)
            self._int(amount, 1, _MAX_AMOUNT)
            a = self._account(account)
            if a["status"] == "closed":
                raise Denied(f"account {account} is closed")
            if a["balance"] < amount:
                raise Insufficient(f"account {account} has {a['balance']}")
            a["balance"] -= amount
            a["ledger"].append((-amount, "withdraw"))
            return a["balance"]
        return self._run(go)

    def @@pp_list_accounts(self, «after, limit»):
        def go():
            if not isinstance(after, str):
                raise Invalid("bad after")
            self._int(limit, 1, 50)
            names = sorted(n for n in self._accounts if n.encode() > after.encode())
            return names[:limit]
        return self._run(go)

    def @@pp_ledger(self, «account, offset, limit»):
        def go():
            self._name(account)
            self._int(offset, 0)
            self._int(limit, 1, 50)
            return list(self._page(self._account(account)["ledger"], offset, limit))
        return self._run(go)

    def @@pp_ledger_size(self, «account»):
        return self._run(lambda: len(self._account(self._name(account))["ledger"]))

    # Addresses

    def @@pp_add_address(self, «account, country, postal, city»):
        def go():
            a = self._account(self._name(account))
            if a["status"] == "closed":
                raise Denied(f"account {account} is closed")
            self._validate(country, postal, city)
            n = self._new_id()
            self._addresses[n] = {"account": account, "country": country, "postal": postal, "city": city}
            return f"A{n}"
        return self._run(go)

    def @@pp_check_address(self, «country, postal, city»):
        return self._run(lambda: self._validate(country, postal, city))

    def @@pp_address_zone(self, «address»):
        def go():
            n = self._id(address, "A")
            self._get(self._addresses, n, "address")
            return self._zone(n)
        return self._run(go)

    def @@pp_address_owner(self, «address»):
        return self._run(lambda: self._get(self._addresses, self._id(address, "A"), "address")["account"])

    def @@pp_list_addresses(self, «account, offset, limit»):
        def go():
            self._name(account)
            self._int(offset, 0)
            self._int(limit, 1, 50)
            self._account(account)
            ids = [n for n in sorted(self._addresses) if self._addresses[n]["account"] == account]
            return [f"A{n}" for n in self._page(ids, offset, limit)]
        return self._run(go)

    def @@pp_remove_address(self, «address»):
        def go():
            n = self._id(address, "A")
            self._get(self._addresses, n, "address")
            for p in self._parcels.values():
                if p["status"] != "cancelled" and n in (p["from"], p["to"]):
                    raise Conflict(f"address {address} is in use")
            for k in self._pickups.values():
                if k["status"] == "open" and k["address"] == n:
                    raise Conflict(f"address {address} has a pickup")
            del self._addresses[n]
        return self._run(go)

    # Parcels

    def _check_size(self, weight, length, width, height):
        self._int(weight, 1, 70000)
        for side in (length, width, height):
            self._int(side, 1, 200)

    def @@pp_create_parcel(self, «account, weight, length, width, height»):
        def go():
            self._name(account)
            self._check_size(weight, length, width, height)
            a = self._account(account)
            if a["status"] == "closed":
                raise Denied(f"account {account} is closed")
            n = self._new_id()
            self._parcels[n] = {"account": account, "status": "created", "weight": weight,
                                "size": (length, width, height), "from": 0, "to": 0, "origin": 0,
                                "prev": "-", "reason": "-", "events": [("create", "-")]}
            return f"P{n}"
        return self._run(go)

    def @@pp_set_route(self, «parcel, from_, to»):
        def go():
            n, a, b = self._id(parcel, "P"), self._id(from_, "A"), self._id(to, "A")
            p = self._get(self._parcels, n, "parcel")
            src = self._get(self._addresses, a, "address")
            dst = self._get(self._addresses, b, "address")
            if p["status"] != "created":
                raise Conflict(f"parcel {parcel} is {p['status']}")
            if src["account"] != p["account"] or dst["account"] != p["account"]:
                raise Denied("address of another account")
            if a == b:
                raise BadAddress("route starts where it ends")
            p["from"], p["to"] = a, b
        return self._run(go)

    def _parcel(self, parcel):
        return self._get(self._parcels, self._id(parcel, "P"), "parcel")

    def @@pp_parcel_status(self, «parcel»):
        return self._run(lambda: self._parcel(parcel)["status"])

    def @@pp_parcel_owner(self, «parcel»):
        return self._run(lambda: self._parcel(parcel)["account"])

    def @@pp_parcel_route(self, «parcel»):
        def go():
            p = self._parcel(parcel)
            if not p["from"]:
                raise Conflict(f"parcel {parcel} has no route")
            return (f"A{p['from']}", f"A{p['to']}")
        return self._run(go)

    def @@pp_parcel_weight(self, «parcel»):
        return self._run(lambda: self._parcel(parcel)["weight"])

    def @@pp_billable_weight(self, «parcel»):
        return self._run(lambda: self._billable(self._parcel(parcel)))

    def @@pp_resize_parcel(self, «parcel, weight, length, width, height»):
        def go():
            n = self._id(parcel, "P")
            self._check_size(weight, length, width, height)
            p = self._get(self._parcels, n, "parcel")
            if p["status"] != "created":
                raise Conflict(f"parcel {parcel} is {p['status']}")
            p["weight"], p["size"] = weight, (length, width, height)
        return self._run(go)

    def @@pp_cancel_parcel(self, «parcel»):
        def go():
            p = self._parcel(parcel)
            if p["status"] != "created":
                raise Conflict(f"parcel {parcel} is {p['status']}")
            p["status"] = "cancelled"
            p["events"].append(("cancel", "-"))
        return self._run(go)

    def _account_parcels(self, account, status):
        return [n for n in sorted(self._parcels)
                if self._parcels[n]["account"] == account and status in ("", self._parcels[n]["status"])]

    def @@pp_list_parcels(self, «account, status, offset, limit»):
        def go():
            self._name(account)
            self._status_filter(status)
            self._int(offset, 0)
            self._int(limit, 1, 50)
            self._account(account)
            return [f"P{n}" for n in self._page(self._account_parcels(account, status), offset, limit)]
        return self._run(go)

    def @@pp_count_parcels(self, «account, status»):
        def go():
            self._name(account)
            self._status_filter(status)
            self._account(account)
            return len(self._account_parcels(account, status))
        return self._run(go)

    def @@pp_parcel_label(self, «parcel»):
        def go():
            n = self._id(parcel, "P")
            self._get(self._parcels, n, "parcel")
            label = self._live_label_of(n)
            if not label:
                raise NotFound(f"parcel {parcel} has no label")
            return f"L{label}"
        return self._run(go)

    def @@pp_parcel_pickup(self, «parcel»):
        def go():
            n = self._id(parcel, "P")
            self._get(self._parcels, n, "parcel")
            k = self._open_pickup_of(n)
            if not k:
                raise NotFound(f"parcel {parcel} is on no pickup")
            return f"K{k}"
        return self._run(go)

    # Carriers and quotes

    def @@pp_list_carriers(self):
        return self._run(lambda: sorted(self._carriers))

    def @@pp_carrier_up(self, «carrier»):
        return self._run(lambda: self._carrier(self._name(carrier, _CARRIER)))

    def @@pp_list_services(self, «carrier»):
        def go():
            self._carrier(self._name(carrier, _CARRIER))
            return sorted({s for (c, s, _) in self._rates if c == carrier})
        return self._run(go)

    def @@pp_get_quote(self, «parcel, carrier, service»):
        def go():
            n = self._id(parcel, "P")
            self._name(carrier, _CARRIER)
            self._name(service, _CARRIER)
            p = self._get(self._parcels, n, "parcel")
            up = self._carrier(carrier)
            if p["status"] != "created":
                raise Conflict(f"parcel {parcel} is {p['status']}")
            if not p["from"]:
                raise Conflict(f"parcel {parcel} has no route")
            if not up:
                raise Unavailable(f"carrier {carrier} is down")
            zone = 1 + abs(self._zone(p["from"]) - self._zone(p["to"]))
            if (carrier, service, zone) not in self._rates:
                raise NotFound(f"no {carrier} {service} rate for zone {zone}")
            base, per_kg = self._rates[(carrier, service, zone)]
            weight = self._billable(p)
            self._qseq += 1
            self._quotes[self._qseq] = {"parcel": n, "carrier": carrier, "service": service,
                                        "price": base + per_kg * ((weight + 999) // 1000),
                                        "made": self._calls, "weight": weight}
            return f"Q{self._qseq}"
        return self._run(go)

    def @@pp_quote_price(self, «quote»):
        return self._run(lambda: self._quote(self._id(quote, "Q"))["price"])

    def @@pp_quote_left(self, «quote»):
        def go():
            q = self._quote(self._id(quote, "Q"))
            return self._ttl - (self._calls - q["made"])
        return self._run(go)

    def @@pp_quote_parcel(self, «quote»):
        return self._run(lambda: f"P{self._quote(self._id(quote, 'Q'))['parcel']}")

    def @@pp_quote_service(self, «quote»):
        def go():
            q = self._quote(self._id(quote, "Q"))
            return (q["carrier"], q["service"])
        return self._run(go)

    def @@pp_list_quotes(self, «parcel»):
        def go():
            n = self._id(parcel, "P")
            self._get(self._parcels, n, "parcel")
            return [f"Q{k}" for k in sorted(self._quotes)
                    if self._quotes[k]["parcel"] == n and not self._expired(self._quotes[k])]
        return self._run(go)

    # Labels

    def @@pp_buy_label(self, «quote»):
        def go():
            q = self._quote(self._id(quote, "Q"))
            p = self._parcels[q["parcel"]]
            if p["status"] != "created":
                raise Conflict(f"parcel P{q['parcel']} is {p['status']}")
            if not self._carriers[q["carrier"]]:
                raise Unavailable(f"carrier {q['carrier']} is down")
            a = self._accounts[p["account"]]
            if a["balance"] < q["price"]:
                raise Insufficient(f"account {p['account']} has {a['balance']}")
            self._attempt("label", p["account"])
            n = self._new_id()
            self._labels[n] = {"parcel": q["parcel"], "carrier": q["carrier"], "service": q["service"],
                               "price": q["price"], "status": "active"}
            a["balance"] -= q["price"]
            a["ledger"].append((-q["price"], f"L{n}"))
            p["status"] = "labeled"
            p["events"].append(("label", "-"))
            return f"L{n}"
        return self._run(go)

    def _label(self, label):
        return self._get(self._labels, self._id(label, "L"), "label")

    def @@pp_label_price(self, «label»):
        return self._run(lambda: self._label(label)["price"])

    def @@pp_label_tracking(self, «label»):
        def go():
            lb = self._label(label)
            return f"{lb['carrier'].upper()}{int(label[1:]):06d}"
        return self._run(go)

    def @@pp_label_parcel(self, «label»):
        return self._run(lambda: f"P{self._label(label)['parcel']}")

    def @@pp_label_status(self, «label»):
        return self._run(lambda: self._label(label)["status"])

    def @@pp_label_carrier(self, «label»):
        def go():
            lb = self._label(label)
            return (lb["carrier"], lb["service"])
        return self._run(go)

    def @@pp_void_label(self, «label»):
        def go():
            lb = self._label(label)
            p = self._parcels[lb["parcel"]]
            if lb["status"] == "void":
                raise Conflict(f"label {label} is void")
            if p["status"] != "labeled":
                raise Conflict(f"parcel P{lb['parcel']} is {p['status']}")
            if self._open_pickup_of(lb["parcel"]):
                raise Conflict(f"parcel P{lb['parcel']} is on a pickup")
            self._attempt("void", p["account"])
            a = self._accounts[p["account"]]
            a["balance"] += lb["price"]
            a["ledger"].append((lb["price"], label))
            lb["status"] = "void"
            p["status"] = "created"
            p["events"].append(("void", "-"))
            return lb["price"]
        return self._run(go)

    def @@pp_find_tracking(self, «tracking»):
        def go():
            if not isinstance(tracking, str) or not _TRACKING.fullmatch(tracking):
                raise Invalid(f"bad tracking number {tracking!r}")
            digits = tracking.lstrip("ABCDEFGHIJKLMNOPQRSTUVWXYZ")
            carrier, n = tracking[:len(tracking) - len(digits)].lower(), int(digits)
            lb = self._labels.get(n)
            if lb is None or lb["status"] != "active" or lb["carrier"] != carrier or f"{n:06d}" != digits:
                raise NotFound(f"no label with tracking number {tracking}")
            return f"P{lb['parcel']}"
        return self._run(go)

    def @@pp_list_labels(self, «parcel»):
        def go():
            n = self._id(parcel, "P")
            self._get(self._parcels, n, "parcel")
            return [f"L{k}" for k in sorted(self._labels) if self._labels[k]["parcel"] == n]
        return self._run(go)

    # Pickups

    def @@pp_create_pickup(self, «account, address, day»):
        def go():
            self._name(account)
            n = self._id(address, "A")
            self._int(day, 1, 366)
            a = self._account(account)
            addr = self._get(self._addresses, n, "address")
            if a["status"] == "closed":
                raise Denied(f"account {account} is closed")
            if addr["account"] != account:
                raise Denied(f"address {address} belongs to another account")
            for k in self._pickups.values():
                if k["status"] == "open" and k["address"] == n and k["day"] == day:
                    raise Conflict(f"a pickup at {address} on day {day} exists")
            k = self._new_id()
            self._pickups[k] = {"account": account, "address": n, "day": day, "status": "open", "members": []}
            return f"K{k}"
        return self._run(go)

    def @@pp_pickup_add(self, «pickup, parcel»):
        def go():
            k, n = self._id(pickup, "K"), self._id(parcel, "P")
            pk = self._get(self._pickups, k, "pickup")
            p = self._get(self._parcels, n, "parcel")
            if pk["status"] != "open":
                raise Conflict(f"pickup {pickup} is {pk['status']}")
            if p["account"] != pk["account"]:
                raise Denied(f"parcel {parcel} belongs to another account")
            if p["status"] != "labeled":
                raise Conflict(f"parcel {parcel} is {p['status']}")
            if self._open_pickup_of(n):
                raise Conflict(f"parcel {parcel} is on a pickup")
            if p["from"] != pk["address"]:
                raise Conflict(f"parcel {parcel} does not start at the pickup")
            pk["members"].append(n)
        return self._run(go)

    def @@pp_pickup_remove(self, «pickup, parcel»):
        def go():
            k, n = self._id(pickup, "K"), self._id(parcel, "P")
            pk = self._get(self._pickups, k, "pickup")
            self._get(self._parcels, n, "parcel")
            if pk["status"] != "open":
                raise Conflict(f"pickup {pickup} is {pk['status']}")
            if n not in pk["members"]:
                raise Conflict(f"parcel {parcel} is not on pickup {pickup}")
            pk["members"].remove(n)
        return self._run(go)

    def _pickup(self, pickup):
        return self._get(self._pickups, self._id(pickup, "K"), "pickup")

    def @@pp_pickup_parcels(self, «pickup»):
        return self._run(lambda: [f"P{n}" for n in self._pickup(pickup)["members"]])

    def @@pp_pickup_status(self, «pickup»):
        return self._run(lambda: self._pickup(pickup)["status"])

    def @@pp_cancel_pickup(self, «pickup»):
        def go():
            pk = self._pickup(pickup)
            if pk["status"] != "open":
                raise Conflict(f"pickup {pickup} is {pk['status']}")
            pk["status"] = "cancelled"
            pk["members"] = []
        return self._run(go)

    def @@pp_complete_pickup(self, «pickup»):
        def go():
            pk = self._pickup(pickup)
            if pk["status"] != "open":
                raise Conflict(f"pickup {pickup} is {pk['status']}")
            if not pk["members"]:
                raise Conflict(f"pickup {pickup} is empty")
            self._attempt("pickup", pk["account"])
            accepted = 0
            for n in pk["members"]:
                p = self._parcels[n]
                if p["status"] == "labeled":
                    p["status"] = "in_transit"
                    p["events"].append(("accept", "pickup"))
                    accepted += 1
            pk["status"] = "done"
            return accepted
        return self._run(go)

    def @@pp_list_pickups(self, «account, offset, limit»):
        def go():
            self._name(account)
            self._int(offset, 0)
            self._int(limit, 1, 50)
            self._account(account)
            ids = [n for n in sorted(self._pickups) if self._pickups[n]["account"] == account]
            return [f"K{n}" for n in self._page(ids, offset, limit)]
        return self._run(go)

    # Tracking

    def @@pp_scan(self, «parcel, event, place»):
        def go():
            n = self._id(parcel, "P")
            if event not in _CODES:
                raise Invalid(f"bad event code {event!r}")
            self._name(place, _PLACE)
            p = self._get(self._parcels, n, "parcel")
            to = _SCANS.get((event, p["status"]))
            if to is None:
                raise Illegal(f"cannot {event} a parcel that is {p['status']}")
            p["status"] = to
            p["events"].append((event, place))
            return to
        return self._run(go)

    def @@pp_history(self, «parcel, after, limit»):
        def go():
            n = self._id(parcel, "P")
            self._int(after, 0)
            self._int(limit, 1, 20)
            return list(self._get(self._parcels, n, "parcel")["events"][after:after + limit])
        return self._run(go)

    def @@pp_event_count(self, «parcel»):
        return self._run(lambda: len(self._parcel(parcel)["events"]))

    def @@pp_hold(self, «parcel, reason»):
        def go():
            n = self._id(parcel, "P")
            self._name(reason, _PLACE)
            p = self._get(self._parcels, n, "parcel")
            if p["status"] not in ("in_transit", "out_for_delivery"):
                raise Illegal(f"cannot hold a parcel that is {p['status']}")
            p["prev"], p["reason"], p["status"] = p["status"], reason, "held"
            p["events"].append(("hold", reason))
        return self._run(go)

    def @@pp_release(self, «parcel»):
        def go():
            p = self._parcel(parcel)
            if p["status"] != "held":
                raise Illegal(f"cannot release a parcel that is {p['status']}")
            p["status"], p["prev"], p["reason"] = p["prev"], "-", "-"
            p["events"].append(("release", "-"))
            return p["status"]
        return self._run(go)

    def @@pp_hold_reason(self, «parcel»):
        def go():
            p = self._parcel(parcel)
            if p["status"] != "held":
                raise Conflict(f"parcel {parcel} is not held")
            return p["reason"]
        return self._run(go)

    def @@pp_create_return(self, «parcel»):
        def go():
            n = self._id(parcel, "P")
            p = self._get(self._parcels, n, "parcel")
            if p["status"] != "delivered":
                raise Conflict(f"parcel {parcel} is {p['status']}")
            for r in self._parcels.values():
                if r["origin"] == n and r["status"] != "cancelled":
                    raise Conflict(f"parcel {parcel} has a return")
            r = self._new_id()
            self._parcels[r] = {"account": p["account"], "status": "created", "weight": p["weight"],
                                "size": p["size"], "from": p["to"], "to": p["from"], "origin": n,
                                "prev": "-", "reason": "-", "events": [("create", "-")]}
            p["events"].append(("return", f"P{r}"))
            return f"P{r}"
        return self._run(go)

    def @@pp_return_of(self, «parcel»):
        def go():
            n = self._id(parcel, "P")
            self._get(self._parcels, n, "parcel")
            found = [r for r in sorted(self._parcels) if self._parcels[r]["origin"] == n]
            if not found:
                raise NotFound(f"parcel {parcel} has no return")
            return f"P{found[-1]}"
        return self._run(go)


def connect():
    """Load the store. Not counted as a call."""
    if "_ORACLE_FIXTURE" in globals():
        return Client(globals()["_ORACLE_FIXTURE"], None)
    try:
        with open(_FIXTURE) as f:
            text = f.read()
    except FileNotFoundError:
        text = ""
    return Client(text, _STATE)
