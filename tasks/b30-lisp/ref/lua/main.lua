local NIL = { kind = "nil" }
local symbols = {}
local function sym(name)
  symbols[name] = symbols[name] or { kind = "sym", name = name }
  return symbols[name]
end
local QUOTE, IF, DEFINE, SET, LAMBDA, LET, BEGIN =
  sym("quote"), sym("if"), sym("define"), sym("set!"), sym("lambda"), sym("let"), sym("begin")

local function fail(msg) error({ msg = msg }, 0) end
local function cons(a, b) return { kind = "pair", car = a, cdr = b } end
local function is_pair(x) return type(x) == "table" and x.kind == "pair" end

local function from_list(items)
  local out = NIL
  for i = #items, 1, -1 do out = cons(items[i], out) end
  return out
end

local function to_list(x)
  local out = {}
  while is_pair(x) do
    out[#out + 1] = x.car
    x = x.cdr
  end
  return out
end

local function new_env(parent) return { vars = {}, parent = parent } end
local function find(env, s)
  while env do
    if env.vars[s] ~= nil then return env end
    env = env.parent
  end
  fail("unbound symbol: " .. s.name)
end

local toks, pos = {}, 1
local function read()
  local t = toks[pos]
  pos = pos + 1
  if t == "(" then
    local items = {}
    while toks[pos] ~= ")" do items[#items + 1] = read() end
    pos = pos + 1
    return from_list(items)
  elseif t == "'" then
    return from_list({ QUOTE, read() })
  elseif t:match("^%-?%d+$") then
    return math.tointeger(tonumber(t))
  elseif t == "#t" or t == "#f" then
    return t == "#t"
  end
  return sym(t)
end

local function show(x)
  if math.type(x) == "integer" then return tostring(x) end
  if type(x) == "boolean" then return x and "#t" or "#f" end
  if x == NIL then return "()" end
  if x.kind == "sym" then return x.name end
  if x.kind ~= "pair" then return "#<procedure>" end
  local parts = {}
  while is_pair(x) do
    parts[#parts + 1] = show(x.car)
    x = x.cdr
  end
  if x ~= NIL then
    parts[#parts + 1] = "."
    parts[#parts + 1] = show(x)
  end
  return "(" .. table.concat(parts, " ") .. ")"
end

local function ints(xs)
  for _, x in ipairs(xs) do
    if math.type(x) ~= "integer" then fail("type error") end
  end
  return xs
end

local function quotient(a, b)
  ints({ a, b })
  if b == 0 then fail("division by zero") end
  local q = a // b
  if q < 0 and q * b ~= a then q = q + 1 end
  return q
end

local function pair(x)
  if not is_pair(x) then fail("type error") end
  return x
end

local function builtin(fn, lo, hi) return { kind = "builtin", fn = fn, lo = lo, hi = hi or math.huge } end

local GLOBAL = new_env(nil)
for name, b in pairs({
  ["+"] = builtin(function(xs)
    local s = 0
    for _, x in ipairs(ints(xs)) do s = s + x end
    return s
  end, 0),
  ["*"] = builtin(function(xs)
    local p = 1
    for _, x in ipairs(ints(xs)) do p = p * x end
    return p
  end, 0),
  ["-"] = builtin(function(xs)
    ints(xs)
    if #xs == 1 then return -xs[1] end
    local d = xs[1]
    for i = 2, #xs do d = d - xs[i] end
    return d
  end, 1),
  quotient = builtin(function(xs) return quotient(xs[1], xs[2]) end, 2, 2),
  remainder = builtin(function(xs) return xs[1] - xs[2] * quotient(xs[1], xs[2]) end, 2, 2),
  ["="] = builtin(function(xs) return ints(xs)[1] == xs[2] end, 2, 2),
  ["<"] = builtin(function(xs) return ints(xs)[1] < xs[2] end, 2, 2),
  [">"] = builtin(function(xs) return ints(xs)[1] > xs[2] end, 2, 2),
  cons = builtin(function(xs) return cons(xs[1], xs[2]) end, 2, 2),
  car = builtin(function(xs) return pair(xs[1]).car end, 1, 1),
  cdr = builtin(function(xs) return pair(xs[1]).cdr end, 1, 1),
  list = builtin(from_list, 0),
  ["null?"] = builtin(function(xs) return xs[1] == NIL end, 1, 1),
  ["pair?"] = builtin(function(xs) return is_pair(xs[1]) end, 1, 1),
  ["not"] = builtin(function(xs) return xs[1] == false end, 1, 1),
}) do GLOBAL.vars[sym(name)] = b end

local evaluate

local function run(forms, env, first)
  local v
  for i = first, #forms do v = evaluate(forms[i], env) end
  return v
end

evaluate = function(x, env)
  if type(x) ~= "table" or x == NIL then return x end
  if x.kind == "sym" then return find(env, x).vars[x] end
  local head, args = x.car, to_list(x.cdr)
  if head == QUOTE then return args[1] end
  if head == IF then
    if evaluate(args[1], env) ~= false then return evaluate(args[2], env) end
    return evaluate(args[3], env)
  end
  if head == DEFINE then
    if is_pair(args[1]) then
      env.vars[args[1].car] = { kind = "lambda", params = to_list(args[1].cdr), body = args, first = 2, env = env }
      return args[1].car
    end
    env.vars[args[1]] = evaluate(args[2], env)
    return args[1]
  end
  if head == SET then
    local v = evaluate(args[2], env)
    find(env, args[1]).vars[args[1]] = v
    return v
  end
  if head == LAMBDA then
    return { kind = "lambda", params = to_list(args[1]), body = args, first = 2, env = env }
  end
  if head == LET then
    local frame = new_env(env)
    for _, b in ipairs(to_list(args[1])) do frame.vars[b.car] = evaluate(b.cdr.car, env) end
    return run(args, frame, 2)
  end
  if head == BEGIN then return run(args, env, 1) end
  local f = evaluate(head, env)
  local vals = {}
  for i, a in ipairs(args) do vals[i] = evaluate(a, env) end
  local kind = type(f) == "table" and f.kind
  if kind == "builtin" then
    if #vals < f.lo or #vals > f.hi then fail("wrong number of arguments") end
    return f.fn(vals)
  end
  if kind ~= "lambda" then fail("not a procedure") end
  if #vals ~= #f.params then fail("wrong number of arguments") end
  local frame = new_env(f.env)
  for i, p in ipairs(f.params) do frame.vars[p] = vals[i] end
  return run(f.body, frame, f.first)
end

for t in io.read("a"):gsub("[()']", " %0 "):gmatch("%S+") do toks[#toks + 1] = t end
local out = {}
while pos <= #toks do
  local form = read()
  local ok, v = pcall(evaluate, form, GLOBAL)
  if not ok then
    if type(v) ~= "table" then error(v, 0) end
    out[#out + 1] = "error: " .. v.msg
  elseif not (is_pair(form) and form.car == DEFINE) then
    out[#out + 1] = show(v)
  end
end
io.write(table.concat(out, "\n"), "\n")
