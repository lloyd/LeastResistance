local MIN = math.mininteger

local function mul(a, b)
  local r = a * b
  if a ~= 0 and (r // a ~= b or (a == -1 and b == MIN)) then return nil end
  return r
end

-- Evaluates while parsing: post-order evaluation is the order in which the
-- recursive descent finishes each node. The first evaluation error is kept,
-- but parsing goes on because a later syntax error wins over it.
local function evaluate(s)
  local i, col, tok, err = 1, 0, "", nil

  local function advance()
    i = s:find("[^ ]", i) or #s + 1
    local j = s:match("^%d+()", i) or math.min(i + 1, #s + 1)
    col, tok, i = i, s:sub(i, j - 1), j
  end
  local function at(ops)
    return #tok == 1 and ops:find(tok, 1, true) ~= nil
  end
  local function fail(c, msg)
    error({ msg = "error at " .. c .. ": " .. msg })
  end
  local function unexpected()
    fail(col, "unexpected " .. (tok ~= "" and "'" .. tok .. "'" or "end of input"))
  end
  local function bad(c, msg)
    err = err or "error at " .. c .. ": " .. msg
    return 0
  end
  local function fit(v, c)
    return v or bad(c, "overflow")
  end

  local expr, unary

  local function primary()
    if tok:find("^%d") then
      local digits = tok:match("^0*(%d-)$")
      if #digits > 19 or (#digits == 19 and digits > "9223372036854775807") then fail(col, "number too large") end
      local v = math.tointeger(tonumber(tok))
      advance()
      return v
    end
    if not at("(") then unexpected() end
    advance()
    local v = expr()
    if not at(")") then unexpected() end
    advance()
    return v
  end

  function unary()
    if at("-") then
      local c = col
      advance()
      local a = unary()
      return a == MIN and bad(c, "overflow") or -a
    end
    local a = primary()
    if not at("^") then return a end
    local c = col
    advance()
    local b = unary()
    if b < 0 then return bad(c, "negative exponent") end
    if b >= 64 then
      if a < -1 or a > 1 then return bad(c, "overflow") end
      b = 62 + b % 2
    end
    local r = 1
    for _ = 1, b do
      r = mul(r, a)
      if not r then return bad(c, "overflow") end
    end
    return r
  end

  local function term()
    local a = unary()
    while at("*/%") do
      local op, c = tok, col
      advance()
      local b = unary()
      if op == "*" then
        a = fit(mul(a, b), c)
      elseif b == 0 then
        a = bad(c, "division by zero")
      elseif op == "%" then
        a = math.fmod(a, b)
      elseif a == MIN and b == -1 then
        a = bad(c, "overflow")
      else
        a = (a - math.fmod(a, b)) // b
      end
    end
    return a
  end

  function expr()
    local a = term()
    while at("+-") do
      local op, c = tok, col
      advance()
      local b = term()
      local r = op == "+" and a + b or a - b
      local same = (a >= 0) == (b >= 0)
      if op == "-" then same = not same end
      a = (same and (r >= 0) ~= (a >= 0)) and bad(c, "overflow") or r
    end
    return a
  end

  local ok, v = pcall(function()
    advance()
    local v = expr()
    if tok ~= "" then unexpected() end
    return v
  end)
  if not ok then
    if type(v) ~= "table" then error(v, 0) end
    return v.msg
  end
  return err or string.format("%d", v)
end

local n = tonumber(io.read("l"))
local out = {}
for k = 1, n do
  out[k] = evaluate(io.read("l") or "")
end
io.write(table.concat(out, "\n"), "\n")
