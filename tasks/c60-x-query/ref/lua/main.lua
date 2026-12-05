local liftlog = require("liftlog")
local kvtape = require("kvtape")

local TAPE = "lift"
local SCAN = 100
local PAGE = 50
local SET_BATCH = 20
local EX_BATCH = 50
local LAST_DAY = 100000

local KEYWORDS = {}
for _, w in ipairs({ "select", "from", "where", "group", "by", "order", "asc", "desc", "limit", "and", "or", "not",
  "count", "sum", "min", "max", "avg", "workouts", "lifts" }) do
  KEYWORDS[w] = true
end
local COMPARE = { ["="] = true, ["!="] = true, ["<"] = true, ["<="] = true, [">"] = true, [">="] = true }
local ATTRS = {
  workouts = { athlete = "name", workout = "int", day = "int", sets = "int", reps = "int", volume = "int",
    top = "int" },
  lifts = { athlete = "name", workout = "int", day = "int", exercise = "name", sets = "int", reps = "int",
    volume = "int", top = "int" },
}

local function kind_of(err)
  return err:match("^([a-z_]+):")
end

local function fatal(err)
  io.stderr:write(tostring(err), "\n")
  os.exit(1)
end

-- Calls liftlog with a token, riding out the rate limit and expiry.
local Session = {}
Session.__index = Session

local function new_session(client, handle, password)
  local token, err = client:@@ll_login(«handle, password»)
  if not token then return nil, err end
  return setmetatable({ client = client, handle = handle, password = password, token = token }, Session)
end

-- fn(client, token) returns a result or nil and an error.
function Session:call(fn)
  while true do
    local res, err = fn(self.client, self.token)
    if res ~= nil then return res end
    local kind = kind_of(err)
    if kind == "rate_limited" then
      local ticks = self:call(function(c, t) return c:@@ll_retry_after(«t») end)
      if ticks > 0 then self:call(function(c, t) return c:@@ll_wait(«t, ticks») end) end
    elseif kind == "expired" then
      local token, lerr = self.client:@@ll_login(«self.handle, self.password»)
      if not token then fatal(lerr) end
      self.token = token
    else
      return nil, err
    end
  end
end

local function must(res, err)
  if res == nil then fatal(err) end
  return res
end

local function sorted_keys(t)
  local out = {}
  for k in pairs(t) do out[#out + 1] = k end
  table.sort(out)
  return out
end

local function starts(s, prefix)
  return s:sub(1, #prefix) == prefix
end

-- The tape and a copy of its live keys.
local Index = {}
Index.__index = Index

local function load_index(store)
  local self = setmetatable({ store = store, keys = {} }, Index)
  local after = ""
  while true do
    local got, err = store:@@scan(«TAPE, "", after, SCAN»)
    if not got then
      if kind_of(err) ~= "not_found" then fatal(err) end
      must(store:@@create(«TAPE»))
      return self
    end
    for _, kv in ipairs(got) do self.keys[kv[1]] = kv[2] end
    if #got < SCAN then return self end
    after = got[#got][1]
  end
end

function Index:workouts_of(athlete)
  local out = {}
  for k, v in pairs(self.keys) do
    if starts(k, "w:") and v == athlete then out[#out + 1] = math.tointeger(tonumber(k:sub(3))) end
  end
  table.sort(out)
  return out
end

function Index:forget_workout(want, w)
  want["w:" .. w], want["d:" .. w], want["n:" .. w] = nil, nil, nil
  local prefix = "l:" .. w .. ":"
  for k in pairs(self.keys) do
    if starts(k, prefix) then want[k] = nil end
  end
end

local function copy(t)
  local out = {}
  for k, v in pairs(t) do out[k] = v end
  return out
end

-- Makes the tape hold want, writing only what differs, in key order.
function Index:write(want)
  local all = copy(self.keys)
  for k, v in pairs(want) do all[k] = v end
  local writes = 0
  for _, k in ipairs(sorted_keys(all)) do
    if want[k] == nil then
      must(self.store:@@remove(«TAPE, k»))
      writes = writes + 1
    elseif self.keys[k] ~= want[k] then
      must(self.store:@@put(«TAPE, k, want[k]»))
      writes = writes + 1
    end
  end
  self.keys = want
  return writes
end

function Index:track(handle, out)
  if self.keys["ath:" .. handle] then
    out[#out + 1] = "track " .. handle .. ": already tracked"
    return
  end
  local athlete, err = self.session:call(function(c, t) return c:@@ll_athlete_find(«t, handle») end)
  if not athlete then
    out[#out + 1] = "track " .. handle .. ": " .. kind_of(err)
    return
  end
  local want = copy(self.keys)
  want["ath:" .. handle] = athlete.id
  self:write(want)
  out[#out + 1] = "track " .. handle .. ": tracked as " .. athlete.id
end

function Index:untrack(handle, out)
  local key = "ath:" .. handle
  if not self.keys[key] then
    out[#out + 1] = "untrack " .. handle .. ": not tracked"
    return
  end
  local want = copy(self.keys)
  local gone = self:workouts_of(self.keys[key])
  for _, w in ipairs(gone) do self:forget_workout(want, w) end
  want[key] = nil
  self:write(want)
  out[#out + 1] = "untrack " .. handle .. ": removed " .. #gone .. " workouts"
end

function Index:list_workouts(athlete)
  local items, cursor = {}, ""
  while true do
    local at = cursor
    local got, err = self.session:call(function(c, t)
      return c:@@ll_workouts_list(«t, athlete, 0, LAST_DAY, at, PAGE»)
    end)
    if not got then return nil, err end
    for _, w in ipairs(got[1]) do items[#items + 1] = w end
    if got[2] == "" then return items end
    cursor = got[2]
  end
end

local function chunks(xs, n)
  local out = {}
  for i = 1, #xs, n do
    local part = {}
    for j = i, math.min(i + n - 1, #xs) do part[#part + 1] = xs[j] end
    out[#out + 1] = part
  end
  return out
end

function Index:refresh(out)
  local want, read = copy(self.keys), {}
  local tracked = {}
  for k, v in pairs(self.keys) do
    if starts(k, "ath:") then tracked[k:sub(5)] = v end
  end
  for _, handle in ipairs(sorted_keys(tracked)) do
    local athlete = tracked[handle]
    local listed, err = self:list_workouts(athlete)
    if not listed then
      out[#out + 1] = "refresh " .. handle .. ": " .. kind_of(err)
    else
      local indexed, seen = {}, {}
      for _, w in ipairs(self:workouts_of(athlete)) do indexed[w] = true end
      for _, w in ipairs(listed) do seen[w.id] = true end
      local fresh, changed, gone, kept = 0, 0, 0, 0
      for w in pairs(indexed) do
        if not seen[w] then
          gone = gone + 1
          self:forget_workout(want, w)
        end
      end
      for _, w in ipairs(listed) do
        local skip = false
        if indexed[w.id] then
          if self.keys["d:" .. w.id] == w.day and self.keys["n:" .. w.id] == w.sets then
            kept = kept + 1
            skip = true
          else
            changed = changed + 1
          end
        else
          fresh = fresh + 1
        end
        if not skip then
          self:forget_workout(want, w.id)
          want["w:" .. w.id], want["d:" .. w.id], want["n:" .. w.id] = athlete, w.day, w.sets
          if w.sets > 0 then read[#read + 1] = w.id end
        end
      end
      out[#out + 1] = string.format("refresh %s: %d new, %d changed, %d gone, %d kept", handle, fresh, changed, gone,
        kept)
    end
  end
  table.sort(read)
  local sets = {}
  for _, ids in ipairs(chunks(read, SET_BATCH)) do
    local got, err = self.session:call(function(c, t) return c:@@ll_sets_for_workouts(«t, ids») end)
    if not got then fatal(err) end
    for _, x in ipairs(got) do sets[#sets + 1] = x end
  end
  local known, unknown = {}, {}
  for k, v in pairs(self.keys) do
    if starts(k, "ex:") then known[v] = true end
  end
  for _, x in ipairs(sets) do
    if not known[x.exercise] then
      known[x.exercise] = true
      unknown[#unknown + 1] = x.exercise
    end
  end
  table.sort(unknown)
  for _, ids in ipairs(chunks(unknown, EX_BATCH)) do
    local got, err = self.session:call(function(c, t) return c:@@ll_exercises_get_many(«t, ids») end)
    if not got then fatal(err) end
    for _, e in ipairs(got) do want["ex:" .. e.name] = e.id end
  end
  for _, x in ipairs(sets) do
    local base = "l:" .. x.workout .. ":" .. x.exercise .. ":"
    want[base .. "s"] = (want[base .. "s"] or 0) + 1
    want[base .. "r"] = (want[base .. "r"] or 0) + x.reps
    want[base .. "v"] = (want[base .. "v"] or 0) + x.grams * x.reps
    want[base .. "t"] = math.max(want[base .. "t"] or 0, x.grams)
  end
  out[#out + 1] = "refresh: " .. self:write(want) .. " writes"
end

function Index:tables()
  local keys = self.keys
  local handles, names = {}, {}
  for k, v in pairs(keys) do
    if starts(k, "ath:") then handles[v] = k:sub(5) end
    if starts(k, "ex:") then names[v] = k:sub(4) end
  end
  local workouts, lifts = {}, {}
  for k, v in pairs(keys) do
    if starts(k, "w:") then
      local w = math.tointeger(tonumber(k:sub(3)))
      workouts[w] = { athlete = handles[v], workout = w, day = keys["d:" .. w], sets = keys["n:" .. w], reps = 0,
        volume = 0, top = 0 }
    end
  end
  local field = { s = "sets", r = "reps", v = "volume", t = "top" }
  for k, v in pairs(keys) do
    local ws, es, f = k:match("^l:(%d+):(%d+):(%a)$")
    if ws then
      local w, e = math.tointeger(tonumber(ws)), math.tointeger(tonumber(es))
      local id = ws .. ":" .. es
      local row = lifts[id]
      if not row then
        row = { athlete = workouts[w].athlete, workout = w, day = workouts[w].day, exercise = names[e], eid = e }
        lifts[id] = row
      end
      row[field[f]] = v
    end
  end
  local wrows, lrows = {}, {}
  for _, row in pairs(lifts) do
    local owner = workouts[row.workout]
    owner.reps = owner.reps + row.reps
    owner.volume = owner.volume + row.volume
    owner.top = math.max(owner.top, row.top)
    lrows[#lrows + 1] = row
  end
  for _, row in pairs(workouts) do wrows[#wrows + 1] = row end
  table.sort(wrows, function(a, b) return a.workout < b.workout end)
  table.sort(lrows, function(a, b)
    if a.workout ~= b.workout then return a.workout < b.workout end
    return a.eid < b.eid
  end)
  return { workouts = wrows, lifts = lrows }
end

-- Query errors are thrown as tables so that real failures stay distinct.
local function qfail(col, problem)
  error({ query = "error at " .. col .. ": " .. problem }, 0)
end

local function tokenize(line)
  local toks, i, n = {}, 1, #line
  while i <= n do
    local ch = line:sub(i, i)
    if ch == " " then
      i = i + 1
    else
      local j, kind = i + 1, nil
      if ch:match("%d") then
        while j <= n and line:sub(j, j):match("%d") do j = j + 1 end
        if j - i > 15 then qfail(i, "bad token") end
        kind = "int"
      elseif ch:match("[a-z_]") then
        while j <= n and line:sub(j, j):match("[a-z0-9_]") do j = j + 1 end
        kind = KEYWORDS[line:sub(i, j - 1)] and "kw" or "ident"
      elseif ch == "'" then
        while j <= n and line:sub(j, j):match("[a-z0-9_]") do j = j + 1 end
        if j > n or line:sub(j, j) ~= "'" or j - i < 2 or j - i > 25 then qfail(i, "bad token") end
        j = j + 1
        kind = "name"
      else
        local two = line:sub(i, i + 1)
        if two == "!=" or two == "<=" or two == ">=" then
          j = i + 2
          kind = "sym"
        elseif (",()*+-/%=<>"):find(ch, 1, true) then
          kind = "sym"
        else
          qfail(i, "bad token")
        end
      end
      toks[#toks + 1] = { kind = kind, text = line:sub(i, j - 1), col = i }
      i = j
    end
  end
  toks[#toks + 1] = { kind = "end", text = "end", col = n + 1 }
  return toks
end

-- Recursive descent. The grammar needs one token of lookahead, so the first
-- token no rule accepts is the first one no query can continue with.
local Parser = {}
Parser.__index = Parser

function Parser:current()
  return self.toks[self.pos]
end

function Parser:at(...)
  local t = self.toks[self.pos]
  if t.kind ~= "kw" and t.kind ~= "sym" then return false end
  for _, text in ipairs({ ... }) do
    if t.text == text then return true end
  end
  return false
end

function Parser:advance()
  local t = self.toks[self.pos]
  self.pos = self.pos + 1
  return t
end

function Parser:fail()
  local t = self.toks[self.pos]
  qfail(t.col, "unexpected " .. t.text)
end

function Parser:expect(text)
  if not self:at(text) then self:fail() end
  return self:advance()
end

function Parser:comma_list(item)
  local items = { item() }
  while self:at(",") do
    self:advance()
    items[#items + 1] = item()
  end
  return items
end

function Parser:chain(operand, ops)
  local left = operand()
  while self:at(table.unpack(ops)) do
    local t = self:advance()
    left = { k = "bin", op = t.text, l = left, r = operand(), col = t.col }
  end
  return left
end

function Parser:expr()
  return self:chain(function() return self:conj() end, { "or" })
end

function Parser:conj()
  return self:chain(function() return self:neg() end, { "and" })
end

function Parser:sum()
  return self:chain(function() return self:term() end, { "+", "-" })
end

function Parser:neg()
  if self:at("not") then
    local col = self:advance().col
    return { k = "not", e = self:neg(), col = col }
  end
  local left = self:sum()
  if not self:at("=", "!=", "<", "<=", ">", ">=") then return left end
  local t = self:advance()
  return { k = "bin", op = t.text, l = left, r = self:sum(), col = t.col }
end

function Parser:term()
  return self:chain(function() return self:unary() end, { "*", "/", "%" })
end

function Parser:unary()
  local t = self:current()
  if self:at("-") then
    self:advance()
    return { k = "minus", e = self:unary(), col = t.col }
  end
  if t.kind == "int" then
    self:advance()
    return { k = "int", v = math.tointeger(tonumber(t.text)), col = t.col }
  end
  if t.kind == "name" then
    self:advance()
    return { k = "name", v = t.text:sub(2, -2), col = t.col }
  end
  if t.kind == "ident" then
    self:advance()
    return { k = "attr", name = t.text, col = t.col }
  end
  if self:at("(") then
    self:advance()
    local e = self:expr()
    self:expect(")")
    return e
  end
  if self:at("count") then
    self:advance()
    self:expect("(")
    self:expect("*")
    self:expect(")")
    return { k = "agg", fn = "count", col = t.col }
  end
  if self:at("sum", "min", "max", "avg") then
    self:advance()
    self:expect("(")
    local e = self:expr()
    self:expect(")")
    return { k = "agg", fn = t.text, e = e, col = t.col }
  end
  self:fail()
end

function Parser:query()
  self:expect("select")
  local q = { items = self:comma_list(function() return self:expr() end), group = {}, order = {} }
  self:expect("from")
  if not self:at("workouts", "lifts") then self:fail() end
  q.table = self:advance().text
  if self:at("where") then
    q.where_col = self:advance().col
    q.where = self:expr()
  end
  if self:at("group") then
    self:advance()
    self:expect("by")
    q.group = self:comma_list(function()
      if self:current().kind ~= "ident" then self:fail() end
      return self:advance()
    end)
  end
  if self:at("order") then
    self:advance()
    self:expect("by")
    q.order = self:comma_list(function()
      local e = self:expr()
      local desc = false
      if self:at("asc", "desc") then desc = self:advance().text == "desc" end
      return { e = e, desc = desc }
    end)
  end
  if self:at("limit") then
    self:advance()
    if self:current().kind ~= "int" then self:fail() end
    q.limit = math.tointeger(tonumber(self:advance().text))
  end
  if self:current().kind ~= "end" then self:fail() end
  return q
end

local function has_aggregate(e)
  if e.k == "agg" then return true end
  if e.k == "bin" then return has_aggregate(e.l) or has_aggregate(e.r) end
  if e.k == "minus" or e.k == "not" then return has_aggregate(e.e) end
  return false
end

-- Throws the first problem; returns whether the query is aggregated.
local function check(q)
  local attrs = ATTRS[q.table]
  local grouped = {}
  for _, g in ipairs(q.group) do grouped[g.text] = true end
  local aggregated = #q.group > 0
  for _, e in ipairs(q.items) do aggregated = aggregated or has_aggregate(e) end

  local function typed(e, clause, inside)
    if e.k == "int" or e.k == "name" then return e.k end
    if e.k == "attr" then
      if not attrs[e.name] then qfail(e.col, "unknown attribute " .. e.name) end
      if aggregated and clause ~= "where" and not inside and not grouped[e.name] then
        qfail(e.col, "ungrouped attribute " .. e.name)
      end
      return attrs[e.name]
    end
    if e.k == "agg" then
      local t = e.e and typed(e.e, clause, true) or "int"
      if inside or clause == "where" or (clause == "order" and not aggregated) then
        qfail(e.col, "misplaced aggregate")
      end
      if t ~= "int" then qfail(e.col, "type mismatch") end
      return "int"
    end
    if e.k == "minus" or e.k == "not" then
      if typed(e.e, clause, inside) ~= "int" then qfail(e.col, "type mismatch") end
      return "int"
    end
    local a, b = typed(e.l, clause, inside), typed(e.r, clause, inside)
    local bad
    if COMPARE[e.op] then bad = a ~= b else bad = a ~= "int" or b ~= "int" end
    if bad then qfail(e.col, "type mismatch") end
    return "int"
  end

  for _, e in ipairs(q.items) do typed(e, "select", false) end
  if q.where and typed(q.where, "where", false) ~= "int" then qfail(q.where_col, "type mismatch") end
  for _, g in ipairs(q.group) do
    if not attrs[g.text] then qfail(g.col, "unknown attribute " .. g.text) end
  end
  for _, o in ipairs(q.order) do typed(o.e, "order", false) end
  return aggregated
end

-- Lua's // floors; the language truncates toward zero.
local function divide(a, b)
  if b == 0 then return 0 end
  local q = math.abs(a) // math.abs(b)
  if (a < 0) ~= (b < 0) then q = -q end
  return q
end

local function bool(x)
  return x and 1 or 0
end

local function evaluate(e, row, group)
  local k = e.k
  if k == "int" or k == "name" then return e.v end
  if k == "attr" then return row[e.name] end
  if k == "agg" then
    if e.fn == "count" then return #group end
    if #group == 0 then return 0 end
    local total, lo, hi = 0, nil, nil
    for _, r in ipairs(group) do
      local v = evaluate(e.e, r, nil)
      total = total + v
      if lo == nil or v < lo then lo = v end
      if hi == nil or v > hi then hi = v end
    end
    if e.fn == "min" then return lo end
    if e.fn == "max" then return hi end
    if e.fn == "sum" then return total end
    local n = #group
    local q = divide(total, n)
    if 2 * math.abs(total - q * n) >= n then q = q + (total > 0 and 1 or -1) end
    return q
  end
  if k == "minus" then return -evaluate(e.e, row, group) end
  if k == "not" then return bool(evaluate(e.e, row, group) == 0) end
  local a, b, op = evaluate(e.l, row, group), evaluate(e.r, row, group), e.op
  if op == "and" then return bool(a ~= 0 and b ~= 0) end
  if op == "or" then return bool(a ~= 0 or b ~= 0) end
  if op == "=" then return bool(a == b) end
  if op == "!=" then return bool(a ~= b) end
  if op == "<" then return bool(a < b) end
  if op == "<=" then return bool(a <= b) end
  if op == ">" then return bool(a > b) end
  if op == ">=" then return bool(a >= b) end
  if op == "+" then return a + b end
  if op == "-" then return a - b end
  if op == "*" then return a * b end
  if op == "/" then return divide(a, b) end
  if b == 0 then return 0 end
  return a - divide(a, b) * b
end

local function compare(a, b)
  if a < b then return -1 end
  if a > b then return 1 end
  return 0
end

local function answer(line, tables)
  local ok, q, aggregated = pcall(function()
    local parsed = setmetatable({ toks = tokenize(line), pos = 1 }, Parser):query()
    return parsed, check(parsed)
  end)
  if not ok then
    if type(q) == "table" and q.query then return { q.query } end
    error(q, 0)
  end
  local rows = {}
  for _, r in ipairs(tables[q.table]) do
    if not q.where or evaluate(q.where, r, nil) ~= 0 then rows[#rows + 1] = r end
  end
  local units = {}
  if not aggregated then
    for _, r in ipairs(rows) do units[#units + 1] = { row = r } end
  elseif #q.group == 0 then
    units[1] = { group = rows }
  else
    local groups, order = {}, {}
    for _, r in ipairs(rows) do
      local parts = {}
      for i, g in ipairs(q.group) do parts[i] = tostring(r[g.text]) end
      local id = table.concat(parts, "\0")
      if not groups[id] then
        groups[id] = { row = r, group = {} }
        order[#order + 1] = groups[id]
      end
      local list = groups[id].group
      list[#list + 1] = r
    end
    table.sort(order, function(a, b)
      for _, g in ipairs(q.group) do
        local c = compare(a.row[g.text], b.row[g.text])
        if c ~= 0 then return c < 0 end
      end
      return false
    end)
    units = order
  end
  local result = {}
  for i, u in ipairs(units) do
    local values, keys = {}, {}
    for j, e in ipairs(q.items) do values[j] = tostring(evaluate(e, u.row, u.group)) end
    for j, o in ipairs(q.order) do keys[j] = evaluate(o.e, u.row, u.group) end
    result[i] = { values = values, keys = keys, pos = i }
  end
  -- table.sort is not stable: the original position breaks ties.
  table.sort(result, function(a, b)
    for i, o in ipairs(q.order) do
      local c = compare(a.keys[i], b.keys[i])
      if c ~= 0 then
        if o.desc then return c > 0 end
        return c < 0
      end
    end
    return a.pos < b.pos
  end)
  local n = #result
  if q.limit and q.limit < n then n = q.limit end
  local out = { "rows " .. n }
  for i = 1, n do out[#out + 1] = table.concat(result[i].values, " ") end
  return out
end

local function main()
  local lines = {}
  for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
  local handle, password = lines[1]:match("^login (%S+) (%S+)$")
  local index = load_index(kvtape.connect())
  local session, err = new_session(liftlog.connect(), handle, password)
  if not session then
    if kind_of(err) ~= "denied" then fatal(err) end
    io.write("login denied\n")
    return
  end
  index.session = session
  local out, tables = {}, nil
  for i = 2, #lines do
    local line = lines[i]
    local word, arg = line:match("^(%S+)%s*(%S*)")
    if word == "track" then
      index:track(arg, out)
      tables = nil
    elseif word == "untrack" then
      index:untrack(arg, out)
      tables = nil
    elseif word == "refresh" then
      index:refresh(out)
      tables = nil
    else
      tables = tables or index:tables()
      for _, l in ipairs(answer(line, tables)) do out[#out + 1] = l end
    end
  end
  io.write(table.concat(out, "\n"), #out > 0 and "\n" or "")
end

main()
