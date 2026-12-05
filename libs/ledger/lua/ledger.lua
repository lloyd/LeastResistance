-- ledger: double-entry books in integer minor units. See ledger.md.
local M = {}

local FIXTURE = "ledger_fixture.txt"
local STATE = "ledger_state.txt"
local TYPES = { asset = true, liability = true, equity = true, income = true, expense = true }
local ACCOUNT_MAX = 48
local AMOUNT_MAX = 1000000000
local RATE_MAX = 1000000
local SCALE_MAX = 4
local CURRENCIES_MAX = 16
local DRAFTS_MAX = 8
local LINES_MAX = 20
local PAGE_MAX = 100

local function is_int(v) return math.type(v) == "integer" end
local function is_text(v) return type(v) == "string" end

local function fail(kind, msg) error({ kind, msg }, 0) end

local function valid_code(s)
  return is_text(s) and s:find("^[A-Z][A-Z][A-Z]$") ~= nil
end

local function valid_segment(s)
  return #s >= 1 and #s <= 16 and s:find("^[a-z][a-z0-9_]*$") ~= nil
end

local function valid_account(s)
  if not is_text(s) or #s > ACCOUNT_MAX then return false end
  local n, start = 0, 1
  while true do
    n = n + 1
    local i = s:find(":", start, true)
    local seg = s:sub(start, (i or 0) - 1)
    if n > 4 or not valid_segment(seg) then return false end
    if not i then return true end
    start = i + 1
  end
end

local function valid_key(s)
  return is_text(s) and #s >= 1 and #s <= 40 and s:find("^[a-z0-9][a-z0-9_.:%-]*$") ~= nil
end

local function valid_memo(s)
  return is_text(s) and #s >= 1 and #s <= 32 and s:find("^[a-z0-9_.:%-]+$") ~= nil
end

local function valid_date(d)
  if not is_int(d) then return false end
  local y, m, day = d // 10000, d // 100 % 100, d % 100
  return y >= 1900 and y <= 2999 and m >= 1 and m <= 12 and day >= 1 and day <= 31
end

local function valid_period(p)
  if not is_int(p) then return false end
  local y, m = p // 100, p % 100
  return y >= 1900 and y <= 2999 and m >= 1 and m <= 12
end

local function check_code(code)
  if not valid_code(code) then fail("invalid", "bad currency code " .. tostring(code)) end
end

local function check_account(name)
  if not valid_account(name) then fail("invalid", "bad account name " .. tostring(name)) end
end

local function check_limit(limit)
  if not is_int(limit) or limit < 1 or limit > PAGE_MAX then fail("invalid", "bad limit " .. tostring(limit)) end
end

local function check_amount(amount)
  if not is_int(amount) or amount < -AMOUNT_MAX or amount > AMOUNT_MAX then
    fail("invalid", "bad amount " .. tostring(amount))
  end
end

local function check_post_key(key)
  if not is_text(key) or (key ~= "" and not valid_key(key)) then fail("invalid", "bad key " .. tostring(key)) end
end

local function check_date(date)
  if not valid_date(date) then fail("invalid", "bad date " .. tostring(date)) end
end

local function check_period(period)
  if not valid_period(period) then fail("invalid", "bad period " .. tostring(period)) end
end

local function check_seq(after)
  if not is_int(after) then fail("invalid", "bad sequence number " .. tostring(after)) end
end

local function check_text(s)
  if not is_text(s) then fail("invalid", "bad text " .. tostring(s)) end
end

local function parent_of(name)
  return name:match("^(.*):[^:]*$") or ""
end

local function depth_of(name)
  local _, n = name:gsub(":", "")
  return n
end

local function starts_with(s, prefix)
  return s:sub(1, #prefix) == prefix
end

local function sorted_keys(t)
  local keys = {}
  for k in pairs(t) do keys[#keys + 1] = k end
  table.sort(keys)
  return keys
end

local function copy_lines(lines)
  local out = {}
  for i, l in ipairs(lines) do out[i] = { l[1], l[2] } end
  return out
end

local Client = {}
Client.__index = Client

local function parse(text)
  local c = {
    currencies = {}, rates = {}, accounts = {}, periods = {}, entries = {}, drafts = {}, faults = {},
    attempts = 0, next = 1, calls = 0,
  }
  -- Lines attach to the entry or draft most recently read.
  local lines
  for raw in text:gmatch("[^\n]+") do
    local f = {}
    for w in raw:gmatch("%S+") do f[#f + 1] = w end
    local function n(i) return math.tointeger(tonumber(f[i])) end
    if f[1] == "currency" then
      c.currencies[f[2]] = n(3)
    elseif f[1] == "rate" then
      c.rates[f[2] .. " " .. f[3]] = { n(4), n(5) }
    elseif f[1] == "account" then
      c.accounts[f[2]] = { kind = f[3], currency = f[4], closed = f[5] == "closed" }
    elseif f[1] == "period" then
      c.periods[n(2)] = true
    elseif f[1] == "entry" then
      local e = { seq = n(2), date = n(3), key = f[4] == "-" and "" or f[4], memo = f[5], reverses = n(6), lines = {} }
      c.entries[#c.entries + 1] = e
      lines = e.lines
    elseif f[1] == "draft" then
      local d = { memo = f[3], lines = {} }
      c.drafts[n(2)] = d
      lines = d.lines
    elseif f[1] == "line" then
      if lines then lines[#lines + 1] = { f[2], n(3) } end
    elseif f[1] == "fault" then
      c.faults[n(2)] = f[3]
    elseif f[1] == "attempts" then
      c.attempts = n(2)
    end
  end
  for id in pairs(c.drafts) do
    if id + 1 > c.next then c.next = id + 1 end
  end
  return setmetatable(c, Client)
end

function Client:_dump()
  local out = {}
  local function add(s) out[#out + 1] = s .. "\n" end
  local function add_lines(lines)
    for _, l in ipairs(lines) do add(string.format("line %s %d", l[1], l[2])) end
  end
  for _, code in ipairs(sorted_keys(self.currencies)) do add(string.format("currency %s %d", code, self.currencies[code])) end
  for _, k in ipairs(sorted_keys(self.rates)) do
    local r = self.rates[k]
    add(string.format("rate %s %d %d", k, r[1], r[2]))
  end
  for _, name in ipairs(sorted_keys(self.accounts)) do
    local a = self.accounts[name]
    add(string.format("account %s %s %s %s", name, a.kind, a.currency, a.closed and "closed" or "open"))
  end
  for _, p in ipairs(sorted_keys(self.periods)) do add(string.format("period %d", p)) end
  for _, e in ipairs(self.entries) do
    add(string.format("entry %d %d %s %s %d", e.seq, e.date, e.key == "" and "-" or e.key, e.memo, e.reverses))
    add_lines(e.lines)
  end
  for _, id in ipairs(sorted_keys(self.drafts)) do
    add(string.format("draft %d %s", id, self.drafts[id].memo))
    add_lines(self.drafts[id].lines)
  end
  for _, k in ipairs(sorted_keys(self.faults)) do add(string.format("fault %d %s", k, self.faults[k])) end
  add(string.format("attempts %d", self.attempts))
  return table.concat(out)
end

-- Counts the call, runs it, saves the store, and turns a raised
-- {kind, message} into the nil, "kind: message" convention.
function Client:_run(fn)
  self.calls = self.calls + 1
  local ok, a, b = pcall(fn)
  if self.save then
    local f = assert(io.open(self.save, "w"))
    f:write(self:_dump(), "calls ", self.calls, "\n")
    f:close()
  end
  if ok then return a, b end
  if type(a) == "table" then return nil, a[1] .. ": " .. a[2] end
  error(a, 0)
end

function Client:_currency(code)
  if self.currencies[code] == nil then fail("not_found", "no currency " .. code) end
end

function Client:_account(name)
  local a = self.accounts[name]
  if not a then fail("not_found", "no account " .. name) end
  return a
end

function Client:_draft(id)
  local d = self.drafts[id]
  if not d then fail("not_found", "no draft " .. tostring(id)) end
  return d
end

function Client:_entry(seq)
  if not is_int(seq) or seq < 1 or seq > #self.entries then fail("not_found", "no entry " .. tostring(seq)) end
  return self.entries[seq]
end

function Client:_by_key(key)
  if key == "" then return 0 end
  for _, e in ipairs(self.entries) do
    if e.key == key then return e.seq end
  end
  return 0
end

function Client:_check_as_of(as_of)
  if not is_int(as_of) or as_of < 0 or as_of > #self.entries then
    fail("invalid", "bad sequence number " .. tostring(as_of))
  end
end

function Client:_sum(as_of, match)
  local total = 0
  for i = 1, as_of do
    for _, l in ipairs(self.entries[i].lines) do
      if match(l[1]) then total = total + l[2] end
    end
  end
  return total
end

function Client:_any_closed(lines)
  for _, l in ipairs(lines) do
    if self.accounts[l[1]].closed then fail("closed", "account " .. l[1] .. " is closed") end
  end
end

function Client:_reversal_of(seq)
  for _, x in ipairs(self.entries) do
    if x.reverses == seq then return x.seq end
  end
  return 0
end

function Client:_rate(base, quote)
  check_code(base)
  check_code(quote)
  self:_currency(base)
  self:_currency(quote)
  local r = self.rates[base .. " " .. quote]
  if not r then fail("not_found", "no rate " .. base .. " " .. quote) end
  return r
end

-- The step every write shares: count the attempt, apply any scripted fault,
-- then append the entry. A lost reply still commits, so a retry with the same
-- key finds the entry.
function Client:_commit(date, key, memo, reverses, lines, draft)
  self.attempts = self.attempts + 1
  local fault = self.faults[self.attempts]
  if fault == "fail" then fail("retryable", "attempt " .. self.attempts .. " failed") end
  local seq = #self.entries + 1
  self.entries[seq] = { seq = seq, date = date, key = key, memo = memo, reverses = reverses, lines = copy_lines(lines) }
  if draft then self.drafts[draft] = nil end
  if fault == "lost" then fail("retryable", "attempt " .. self.attempts .. " lost its reply") end
  return seq
end

function Client:@@lg_add_currency(«code, scale»)
  return self:_run(function()
    check_code(code)
    if not is_int(scale) or scale < 0 or scale > SCALE_MAX then fail("invalid", "bad scale " .. tostring(scale)) end
    if self.currencies[code] then fail("conflict", "currency " .. code .. " exists") end
    if #sorted_keys(self.currencies) >= CURRENCIES_MAX then fail("conflict", "too many currencies") end
    self.currencies[code] = scale
    return true
  end)
end

function Client:@@lg_currency_scale(«code»)
  return self:_run(function()
    check_code(code)
    self:_currency(code)
    return self.currencies[code]
  end)
end

function Client:@@lg_currencies()
  return self:_run(function() return sorted_keys(self.currencies) end)
end

function Client:@@lg_drop_currency(«code»)
  return self:_run(function()
    check_code(code)
    self:_currency(code)
    for _, a in pairs(self.accounts) do
      if a.currency == code then fail("conflict", "currency " .. code .. " has accounts") end
    end
    for k in pairs(self.rates) do
      if k:sub(1, 3) == code or k:sub(5, 7) == code then fail("conflict", "currency " .. code .. " has rates") end
    end
    self.currencies[code] = nil
    return true
  end)
end

function Client:@@lg_set_rate(«base, quote, num, den»)
  return self:_run(function()
    check_code(base)
    check_code(quote)
    if base == quote then fail("invalid", "a rate needs two currencies") end
    for _, v in ipairs({ num, den }) do
      if not is_int(v) or v < 1 or v > RATE_MAX then fail("invalid", "bad rate term " .. tostring(v)) end
    end
    self:_currency(base)
    self:_currency(quote)
    self.rates[base .. " " .. quote] = { num, den }
    return true
  end)
end

function Client:@@lg_rate(«base, quote»)
  return self:_run(function()
    local r = self:_rate(base, quote)
    return { r[1], r[2] }
  end)
end

function Client:@@lg_drop_rate(«base, quote»)
  return self:_run(function()
    self:_rate(base, quote)
    self.rates[base .. " " .. quote] = nil
    return true
  end)
end

function Client:@@lg_convert(«base, quote, amount»)
  return self:_run(function()
    check_code(base)
    check_code(quote)
    check_amount(amount)
    self:_currency(base)
    self:_currency(quote)
    if base == quote then return amount end
    local r = self:_rate(base, quote)
    local num, den = r[1], r[2]
    local p = math.abs(amount) * num
    local q, rem = p // den, p % den
    if 2 * rem > den or (2 * rem == den and q % 2 == 1) then q = q + 1 end
    if amount < 0 then return -q end
    return q
  end)
end

function Client:@@lg_open_account(«name, kind, currency»)
  return self:_run(function()
    check_account(name)
    if not is_text(kind) or not TYPES[kind] then fail("invalid", "bad account type " .. tostring(kind)) end
    check_code(currency)
    self:_currency(currency)
    local parent = parent_of(name)
    if parent ~= "" then self:_account(parent) end
    if self.accounts[name] then fail("conflict", "account " .. name .. " exists") end
    if parent ~= "" then
      local p = self.accounts[parent]
      if p.kind ~= kind or p.currency ~= currency then fail("conflict", "account " .. name .. " differs from its parent") end
      if p.closed then fail("closed", "account " .. parent .. " is closed") end
    end
    self.accounts[name] = { kind = kind, currency = currency, closed = false }
    return true
  end)
end

function Client:@@lg_account_type(«name»)
  return self:_run(function()
    check_account(name)
    return self:_account(name).kind
  end)
end

function Client:@@lg_account_currency(«name»)
  return self:_run(function()
    check_account(name)
    return self:_account(name).currency
  end)
end

function Client:@@lg_account_exists(«name»)
  return self:_run(function()
    check_account(name)
    return self.accounts[name] ~= nil
  end)
end

function Client:@@lg_account_closed(«name»)
  return self:_run(function()
    check_account(name)
    return self:_account(name).closed
  end)
end

function Client:@@lg_close_account(«name»)
  return self:_run(function()
    check_account(name)
    local a = self:_account(name)
    if a.closed then fail("conflict", "account " .. name .. " is already closed") end
    if self:_sum(#self.entries, function(x) return x == name end) ~= 0 then
      fail("conflict", "account " .. name .. " has a balance")
    end
    for k, v in pairs(self.accounts) do
      if starts_with(k, name .. ":") and not v.closed then fail("conflict", "account " .. name .. " has open children") end
    end
    a.closed = true
    return true
  end)
end

function Client:@@lg_reopen_account(«name»)
  return self:_run(function()
    check_account(name)
    local a = self:_account(name)
    if not a.closed then fail("conflict", "account " .. name .. " is open") end
    local parent = parent_of(name)
    if parent ~= "" and self.accounts[parent].closed then fail("closed", "account " .. parent .. " is closed") end
    a.closed = false
    return true
  end)
end

function Client:@@lg_children(«parent, after, limit»)
  return self:_run(function()
    check_text(parent)
    check_text(after)
    if parent ~= "" then check_account(parent) end
    check_limit(limit)
    if parent ~= "" then self:_account(parent) end
    local prefix = parent == "" and "" or parent .. ":"
    local depth = parent == "" and 0 or depth_of(parent) + 1
    local out = {}
    for _, n in ipairs(sorted_keys(self.accounts)) do
      if #out < limit and starts_with(n, prefix) and depth_of(n) == depth and n > after then out[#out + 1] = n end
    end
    return out
  end)
end

function Client:@@lg_accounts(«after, limit»)
  return self:_run(function()
    check_text(after)
    check_limit(limit)
    local out = {}
    for _, n in ipairs(sorted_keys(self.accounts)) do
      if #out < limit and n > after then out[#out + 1] = n end
    end
    return out
  end)
end

function Client:@@lg_new_draft(«memo»)
  return self:_run(function()
    if not valid_memo(memo) then fail("invalid", "bad memo " .. tostring(memo)) end
    if #sorted_keys(self.drafts) >= DRAFTS_MAX then fail("conflict", "too many open drafts") end
    local id = self.next
    self.drafts[id] = { memo = memo, lines = {} }
    self.next = id + 1
    return id
  end)
end

function Client:@@lg_draft_add(«draft, account, amount»)
  return self:_run(function()
    check_account(account)
    check_amount(amount)
    if amount == 0 then fail("invalid", "a line needs a nonzero amount") end
    local d = self:_draft(draft)
    local a = self:_account(account)
    if a.closed then fail("closed", "account " .. account .. " is closed") end
    for _, l in ipairs(d.lines) do
      if l[1] == account then fail("conflict", "account " .. account .. " is already on the draft") end
    end
    if #d.lines >= LINES_MAX then fail("conflict", "the draft is full") end
    d.lines[#d.lines + 1] = { account, amount }
    return true
  end)
end

function Client:@@lg_draft_remove(«draft, account»)
  return self:_run(function()
    check_account(account)
    local d = self:_draft(draft)
    for i, l in ipairs(d.lines) do
      if l[1] == account then
        table.remove(d.lines, i)
        return true
      end
    end
    fail("not_found", "account " .. account .. " is not on the draft")
  end)
end

function Client:@@lg_draft_lines(«draft»)
  return self:_run(function() return copy_lines(self:_draft(draft).lines) end)
end

function Client:@@lg_draft_imbalance(«draft, currency»)
  return self:_run(function()
    check_code(currency)
    local d = self:_draft(draft)
    self:_currency(currency)
    local total = 0
    for _, l in ipairs(d.lines) do
      if self.accounts[l[1]].currency == currency then total = total + l[2] end
    end
    return total
  end)
end

function Client:@@lg_draft_discard(«draft»)
  return self:_run(function()
    self:_draft(draft)
    self.drafts[draft] = nil
    return true
  end)
end

function Client:@@lg_drafts()
  return self:_run(function() return sorted_keys(self.drafts) end)
end

function Client:@@lg_post(«draft, key, date»)
  return self:_run(function()
    check_post_key(key)
    check_date(date)
    local seen = self:_by_key(key)
    if seen ~= 0 then return seen end
    local d = self:_draft(draft)
    if self.periods[date // 100] then fail("closed", "period " .. date // 100 .. " is closed") end
    if #d.lines < 2 then fail("invalid", "an entry needs two lines") end
    self:_any_closed(d.lines)
    local totals = {}
    for _, l in ipairs(d.lines) do
      local cur = self.accounts[l[1]].currency
      totals[cur] = (totals[cur] or 0) + l[2]
    end
    for _, t in pairs(totals) do
      if t ~= 0 then fail("unbalanced", "the lines do not sum to zero in every currency") end
    end
    return self:_commit(date, key, d.memo, 0, d.lines, draft)
  end)
end

function Client:@@lg_reverse(«seq, key, date»)
  return self:_run(function()
    check_post_key(key)
    check_date(date)
    local seen = self:_by_key(key)
    if seen ~= 0 then return seen end
    local e = self:_entry(seq)
    if date < e.date then fail("invalid", "a reversal cannot predate its entry") end
    if self.periods[date // 100] then fail("closed", "period " .. date // 100 .. " is closed") end
    if self:_reversal_of(seq) ~= 0 then fail("conflict", "entry " .. seq .. " is already reversed") end
    self:_any_closed(e.lines)
    local lines = {}
    for i, l in ipairs(e.lines) do lines[i] = { l[1], -l[2] } end
    return self:_commit(date, key, e.memo, seq, lines, nil)
  end)
end

function Client:@@lg_entry_by_key(«key»)
  return self:_run(function()
    if not valid_key(key) then fail("invalid", "bad key " .. tostring(key)) end
    local seq = self:_by_key(key)
    if seq == 0 then fail("not_found", "no entry with key " .. key) end
    return seq
  end)
end

function Client:@@lg_entry_date(«seq»)
  return self:_run(function() return self:_entry(seq).date end)
end

function Client:@@lg_entry_memo(«seq»)
  return self:_run(function() return self:_entry(seq).memo end)
end

function Client:@@lg_entry_key(«seq»)
  return self:_run(function() return self:_entry(seq).key end)
end

function Client:@@lg_entry_lines(«seq»)
  return self:_run(function() return copy_lines(self:_entry(seq).lines) end)
end

function Client:@@lg_entry_reverses(«seq»)
  return self:_run(function() return self:_entry(seq).reverses end)
end

function Client:@@lg_entry_reversed_by(«seq»)
  return self:_run(function()
    self:_entry(seq)
    return self:_reversal_of(seq)
  end)
end

function Client:@@lg_last_seq()
  return self:_run(function() return #self.entries end)
end

function Client:@@lg_entries_dated(«first, last, after, limit»)
  return self:_run(function()
    check_date(first)
    check_date(last)
    if first > last then fail("invalid", "first date after last") end
    check_seq(after)
    check_limit(limit)
    local out = {}
    for _, e in ipairs(self.entries) do
      if #out < limit and e.seq > after and first <= e.date and e.date <= last then out[#out + 1] = e.seq end
    end
    return out
  end)
end

function Client:@@lg_keys(«prefix, after, limit»)
  return self:_run(function()
    check_text(prefix)
    check_text(after)
    check_limit(limit)
    local hits = {}
    for _, e in ipairs(self.entries) do
      if e.key ~= "" and starts_with(e.key, prefix) and e.key > after then hits[#hits + 1] = { e.key, e.seq } end
    end
    table.sort(hits, function(a, b) return a[1] < b[1] end)
    for i = #hits, limit + 1, -1 do hits[i] = nil end
    return hits
  end)
end

function Client:@@lg_balance(«account, as_of»)
  return self:_run(function()
    check_account(account)
    self:_check_as_of(as_of)
    self:_account(account)
    return self:_sum(as_of, function(a) return a == account end)
  end)
end

function Client:@@lg_rollup(«account, as_of»)
  return self:_run(function()
    check_account(account)
    self:_check_as_of(as_of)
    self:_account(account)
    local below = account .. ":"
    return self:_sum(as_of, function(a) return a == account or starts_with(a, below) end)
  end)
end

function Client:@@lg_register(«account, after, limit»)
  return self:_run(function()
    check_account(account)
    check_seq(after)
    check_limit(limit)
    self:_account(account)
    local out = {}
    for _, e in ipairs(self.entries) do
      for _, l in ipairs(e.lines) do
        if #out < limit and e.seq > after and l[1] == account then out[#out + 1] = { e.seq, l[2] } end
      end
    end
    return out
  end)
end

function Client:@@lg_close_period(«period»)
  return self:_run(function()
    check_period(period)
    if self.periods[period] then fail("conflict", "period " .. period .. " is already closed") end
    self.periods[period] = true
    return true
  end)
end

function Client:@@lg_reopen_period(«period»)
  return self:_run(function()
    check_period(period)
    if not self.periods[period] then fail("conflict", "period " .. period .. " is open") end
    self.periods[period] = nil
    return true
  end)
end

function Client:@@lg_period_closed(«period»)
  return self:_run(function()
    check_period(period)
    return self.periods[period] == true
  end)
end

function Client:@@lg_closed_periods(«after, limit»)
  return self:_run(function()
    check_seq(after)
    check_limit(limit)
    local out = {}
    for _, p in ipairs(sorted_keys(self.periods)) do
      if #out < limit and p > after then out[#out + 1] = p end
    end
    return out
  end)
end

-- Loads the store. Not counted as a call.
function M.connect()
  local text = ""
  local f = io.open(FIXTURE, "r")
  if f then
    text = f:read("a")
    f:close()
  end
  local c = parse(text)
  c.save = STATE
  return c
end

return M
