-- A ledger that replays account commands from stdin. Money is integer cents
-- throughout: every value is a Lua integer, and only // and % divide.

local CAP = 10000000000
local MAX_SPLIT = 10
local MAX_BASIS_POINTS = 1000
local BASIS = 10000
local BASE = "USD"
-- Rates are kept as integer millionths of a USD per unit, never as floats.
local RATE_ONE = 1000000
local MIN_RATE, MAX_RATE = 10000, 100000000

-- Errors travel through error() as tables, so they can be told apart from bugs.
local function fail(message)
  error({ message = message }, 0)
end

local function bad_command()
  fail("bad command")
end

-- Rounds num / den (den > 0) to the nearest integer, ties to even.
local function round_half_even(num, den)
  -- Lua's // and % floor, so the remainder is never negative.
  local q, r = num // den, num % den
  if 2 * r > den or (2 * r == den and q % 2 == 1) then
    q = q + 1
  end
  return q
end

local function format_money(cents, signed)
  local sign = ""
  if cents < 0 then
    sign = "-"
    cents = -cents
  elseif signed and cents > 0 then
    sign = "+"
  end
  return string.format("%s%d.%02d", sign, cents // 100, cents % 100)
end

local function is_digits(s, max_len)
  return #s >= 1 and #s <= max_len and s:match("^%d+$") ~= nil and (s == "0" or s:sub(1, 1) ~= "0")
end

local function parse_name(s)
  if #s > 16 or not s:match("^%l[%l%d_]*$") then
    bad_command()
  end
  return s
end

local function parse_amount(s, allow_zero)
  local whole, part = s:match("^(%d+)%.(%d%d)$")
  if not whole then
    whole, part = s, "00"
  end
  if not is_digits(whole, 9) then
    bad_command()
  end
  local cents = math.tointeger(whole) * 100 + math.tointeger(part)
  if cents > CAP or (cents == 0 and not allow_zero) then
    bad_command()
  end
  return cents
end

local function is_currency(s)
  return s:match("^%u%u%u$") ~= nil
end

local function parse_currency(s)
  if not is_currency(s) then
    bad_command()
  end
  return s
end

local function parse_rate(s)
  local whole, frac = s:match("^(%d+)%.(%d+)$")
  if not whole then
    whole, frac = s, ""
  end
  if not is_digits(whole, 3) or #frac > 6 then
    bad_command()
  end
  local rate = math.tointeger(whole) * RATE_ONE + math.tointeger(frac .. string.rep("0", 6 - #frac))
  if rate < MIN_RATE or rate > MAX_RATE then
    bad_command()
  end
  return rate
end

local function parse_count(s)
  if s == "0" or not is_digits(s, 9) then
    bad_command()
  end
  return math.tointeger(s)
end

local function parse_basis_points(s)
  local body = s:match("^%-(.*)$") or s
  if s == "-0" or not is_digits(body, 4) then
    bad_command()
  end
  local value = math.tointeger(s)
  if math.abs(value) > MAX_BASIS_POINTS then
    bad_command()
  end
  return value
end

local function arity(args, low, high)
  if #args < low or #args > (high or low) then
    bad_command()
  end
end

local Account = {}
Account.__index = Account

function Account.new(name, currency, limit)
  return setmetatable({
    name = name,
    currency = currency,
    limit = limit,
    balance = 0,
    held = 0,
    holds = 0,
    frozen = false,
    history = {},
  }, Account)
end

-- What lines about the account end with: its currency, unless that is the base.
function Account:suffix()
  return self.currency == BASE and "" or " " .. self.currency
end

function Account:available()
  return self.balance - self.held
end

function Account:check_active()
  if self.frozen then
    fail("account frozen")
  end
end

function Account:check_debit(cents)
  if self:available() - cents < -self.limit then
    fail("insufficient funds")
  end
end

function Account:check_credit(cents)
  if self.balance + cents > CAP then
    fail("limit exceeded")
  end
end

function Account:post(line, kind, cents)
  self.balance = self.balance + cents
  self.history[#self.history + 1] = { line = line, kind = kind, cents = cents }
end

local Ledger = {}
Ledger.__index = Ledger

function Ledger.new()
  return setmetatable({ accounts = {}, holds = {}, next_hold = 1, out = {}, rates = { [BASE] = RATE_ONE } }, Ledger)
end

function Ledger:convert(cents, from, to)
  if from == to then
    return cents
  end
  return round_half_even(cents * self.rates[from], self.rates[to])
end

function Ledger:total_in(currency)
  local total = 0
  for _, account in pairs(self.accounts) do
    total = total + self:convert(account.balance, account.currency, currency)
  end
  return total
end

function Ledger:known_currency(currency)
  if not self.rates[currency] then
    fail("unknown currency")
  end
end

function Ledger:emit(fmt, ...)
  self.out[#self.out + 1] = string.format(fmt, ...)
end

function Ledger:account(name)
  local account = self.accounts[name]
  if not account then
    fail("unknown account")
  end
  return account
end

function Ledger:sorted_accounts()
  local list = {}
  for _, account in pairs(self.accounts) do
    list[#list + 1] = account
  end
  table.sort(list, function(a, b)
    return a.name < b.name
  end)
  return list
end

-- Hold ids in increasing order; the holds table has gaps once holds are dropped.
function Ledger:hold_ids()
  local ids = {}
  for id in pairs(self.holds) do
    ids[#ids + 1] = id
  end
  table.sort(ids)
  return ids
end

function Ledger:find_hold(args)
  arity(args, 1)
  local id = parse_count(args[1])
  local hold = self.holds[id]
  if not hold then
    fail("unknown hold")
  end
  return id, hold
end

function Ledger:drop_hold(id, hold)
  local account = self.accounts[hold.account]
  account.held = account.held - hold.cents
  account.holds = account.holds - 1
  self.holds[id] = nil
end

function Ledger:add_interest(line, account, basis_points)
  local delta = round_half_even(account.balance * basis_points, BASIS)
  if math.abs(account.balance + delta) > CAP then
    fail("limit exceeded")
  end
  if delta ~= 0 then
    account:post(line, "interest", delta)
  end
  self:emit("interest %s %s%s", account.name, format_money(delta, true), account:suffix())
end

-- Each command gets the ledger, the line number and the argument list, and fails through fail().
local commands = {}

function commands.open(l, _, args)
  arity(args, 1, 3)
  local name = parse_name(args[1])
  local currency, rest = BASE, 2
  if args[2] and is_currency(args[2]) then
    currency, rest = args[2], 3
  end
  if #args > rest then
    bad_command()
  end
  local limit = args[rest] and parse_amount(args[rest], true) or 0
  if l.accounts[name] then
    fail("account exists")
  end
  l:known_currency(currency)
  l.accounts[name] = Account.new(name, currency, limit)
end

function commands.close(l, _, args)
  arity(args, 1)
  local account = l:account(parse_name(args[1]))
  if account.balance ~= 0 then
    fail("balance not zero")
  end
  if account.holds > 0 then
    fail("holds pending")
  end
  l.accounts[account.name] = nil
end

function commands.deposit(l, line, args)
  arity(args, 2)
  local name, cents = parse_name(args[1]), parse_amount(args[2])
  local account = l:account(name)
  account:check_active()
  account:check_credit(cents)
  account:post(line, "deposit", cents)
end

function commands.withdraw(l, line, args)
  arity(args, 2)
  local name, cents = parse_name(args[1]), parse_amount(args[2])
  local account = l:account(name)
  account:check_active()
  account:check_debit(cents)
  account:post(line, "withdraw", -cents)
end

function commands.transfer(l, line, args)
  arity(args, 3)
  local from, to = parse_name(args[1]), parse_name(args[2])
  local cents = parse_amount(args[3])
  local source, target = l:account(from), l:account(to)
  if source == target then
    fail("same account")
  end
  source:check_active()
  target:check_active()
  source:check_debit(cents)
  local received = l:convert(cents, source.currency, target.currency)
  if received == 0 then
    fail("amount too small")
  end
  target:check_credit(received)
  source:post(line, "transfer", -cents)
  target:post(line, "transfer", received)
end

function commands.split(l, line, args)
  arity(args, 3, MAX_SPLIT + 2)
  local from, cents = parse_name(args[1]), parse_amount(args[2])
  local names = {}
  for i = 3, #args do
    names[#names + 1] = parse_name(args[i])
  end
  local source = l:account(from)
  local targets = {}
  for i, name in ipairs(names) do
    targets[i] = l:account(name)
  end
  local seen, duplicate = {}, false
  for _, name in ipairs(names) do
    if name == from then
      fail("same account")
    end
    duplicate = duplicate or seen[name] ~= nil
    seen[name] = true
  end
  if duplicate then
    fail("duplicate account")
  end
  source:check_active()
  for _, target in ipairs(targets) do
    target:check_active()
  end
  source:check_debit(cents)
  local k = #targets
  local shares = {}
  for i = 1, k do
    shares[i] = l:convert(cents // k + (i <= cents % k and 1 or 0), source.currency, targets[i].currency)
    if shares[i] == 0 then
      fail("amount too small")
    end
  end
  for i, target in ipairs(targets) do
    target:check_credit(shares[i])
  end
  source:post(line, "split", -cents)
  for i, target in ipairs(targets) do
    target:post(line, "split", shares[i])
  end
end

function commands.interest(l, line, args)
  arity(args, 2)
  local name, basis_points = parse_name(args[1]), parse_basis_points(args[2])
  local account = l:account(name)
  account:check_active()
  l:add_interest(line, account, basis_points)
end

function commands.accrue(l, line, args)
  arity(args, 1)
  local basis_points = parse_basis_points(args[1])
  for _, account in ipairs(l:sorted_accounts()) do
    if not account.frozen then
      -- An account whose balance would leave the range is skipped, not an error.
      local ok, err = pcall(l.add_interest, l, line, account, basis_points)
      if not ok and type(err) ~= "table" then
        error(err, 0)
      end
    end
  end
end

function commands.hold(l, _, args)
  arity(args, 2)
  local name, cents = parse_name(args[1]), parse_amount(args[2])
  local account = l:account(name)
  account:check_active()
  account:check_debit(cents)
  account.held = account.held + cents
  account.holds = account.holds + 1
  l.holds[l.next_hold] = { account = name, cents = cents }
  l:emit("hold %d", l.next_hold)
  l.next_hold = l.next_hold + 1
end

function commands.release(l, _, args)
  l:drop_hold(l:find_hold(args))
end

function commands.capture(l, line, args)
  local id, hold = l:find_hold(args)
  local account = l.accounts[hold.account]
  account:check_active()
  if account.balance - hold.cents < -CAP then
    fail("limit exceeded")
  end
  l:drop_hold(id, hold)
  account:post(line, "capture", -hold.cents)
end

function commands.limit(l, _, args)
  arity(args, 2)
  local name, limit = parse_name(args[1]), parse_amount(args[2], true)
  l:account(name).limit = limit
end

function commands.rename(l, _, args)
  arity(args, 2)
  local from, to = parse_name(args[1]), parse_name(args[2])
  local account = l:account(from)
  if l.accounts[to] then
    fail("account exists")
  end
  l.accounts[from] = nil
  account.name = to
  l.accounts[to] = account
  -- Holds name their account, so they must follow it.
  for _, hold in pairs(l.holds) do
    if hold.account == from then
      hold.account = to
    end
  end
end

function commands.freeze(l, _, args)
  arity(args, 1)
  l:account(parse_name(args[1])).frozen = true
end

function commands.unfreeze(l, _, args)
  arity(args, 1)
  l:account(parse_name(args[1])).frozen = false
end

function commands.show(l, _, args)
  arity(args, 1)
  local a = l:account(parse_name(args[1]))
  local text = string.format("%s balance=%s available=%s limit=%s holds=%d", a.name, format_money(a.balance),
    format_money(a:available()), format_money(a.limit), a.holds)
  if a.frozen then
    text = text .. " frozen"
  end
  l.out[#l.out + 1] = text .. a:suffix()
end

function commands.holds(l, _, args)
  arity(args, 1)
  local account = l:account(parse_name(args[1]))
  local any = false
  for _, id in ipairs(l:hold_ids()) do
    local hold = l.holds[id]
    if hold.account == account.name then
      any = true
      l:emit("%s hold %d %s%s", account.name, id, format_money(hold.cents), account:suffix())
    end
  end
  if not any then
    l:emit("%s no holds", account.name)
  end
end

function commands.history(l, _, args)
  arity(args, 2)
  local name, count = parse_name(args[1]), parse_count(args[2])
  local account = l:account(name)
  local history = account.history
  if #history == 0 then
    l:emit("%s no history", name)
  end
  for i = #history, math.max(1, #history - count + 1), -1 do
    local entry = history[i]
    l:emit("%s %d %s %s%s", name, entry.line, entry.kind, format_money(entry.cents, true), account:suffix())
  end
end

function commands.top(l, _, args)
  arity(args, 1)
  local count = parse_count(args[1])
  local ranked = l:sorted_accounts()
  local value = {}
  for _, a in ipairs(ranked) do
    value[a] = l:convert(a.balance, a.currency, BASE)
  end
  -- table.sort is not stable, so the name order is part of the comparison.
  table.sort(ranked, function(a, b)
    if value[a] ~= value[b] then
      return value[a] > value[b]
    end
    return a.name < b.name
  end)
  for i = 1, math.min(count, #ranked) do
    local a = ranked[i]
    l:emit("top %d %s %s%s", i, a.name, format_money(a.balance), a:suffix())
  end
end

function commands.rate(l, _, args)
  arity(args, 2)
  local currency, rate = parse_currency(args[1]), parse_rate(args[2])
  if currency == BASE then
    fail("base currency")
  end
  l.rates[currency] = rate
end

function commands.report(l, _, args)
  arity(args, 1)
  local currency = parse_currency(args[1])
  l:known_currency(currency)
  l:emit("report %s %s", currency, format_money(l:total_in(currency)))
end

function Ledger:run(line, text)
  local fields = {}
  for field in text:gmatch("[^ \t]+") do
    fields[#fields + 1] = field
  end
  if #fields == 0 or fields[1]:sub(1, 1) == "#" then
    return
  end
  local name = table.remove(fields, 1)
  local command = commands[name]
  local ok, err = pcall(function()
    if not command then
      bad_command()
    end
    command(self, line, fields)
  end)
  if not ok then
    if type(err) ~= "table" then
      error(err, 0)
    end
    self:emit("error %d: %s", line, err.message)
  end
end

function Ledger:finish()
  local held, count = 0, 0
  for _, account in ipairs(self:sorted_accounts()) do
    self:emit("%s %s%s", account.name, format_money(account.balance), account:suffix())
  end
  for _, hold in pairs(self.holds) do
    held = held + self:convert(hold.cents, self.accounts[hold.account].currency, BASE)
    count = count + 1
  end
  self:emit("holds %d %s", count, format_money(held))
  self:emit("total %s", format_money(self:total_in(BASE)))
  return self.out
end

local function main()
  local input = io.read("a")
  local ledger = Ledger.new()
  local number = 0
  -- A final newline ends the last line rather than starting another.
  for text in input:gmatch("([^\n]*)\n") do
    number = number + 1
    ledger:run(number, text)
  end
  local tail = input:match("[^\n]*$")
  if tail ~= "" then
    ledger:run(number + 1, tail)
  end
  io.write(table.concat(ledger:finish(), "\n"), "\n")
end

main()
