local M32 = 0xFFFFFFFF
local MIN = math.mininteger

-- tonumber turns decimals above 2^63 - 1 into floats; accumulating digits wraps mod 2^64 instead.
local function parse(tok)
  if tok:sub(1, 2) == "0x" then return tonumber(tok) end
  local neg, v = tok:sub(1, 1) == "-", 0
  for i = neg and 2 or 1, #tok do v = v * 10 + (tok:byte(i) - 48) end
  return neg and -v or v
end

-- // floors; truncation rounds toward zero when the signs differ and there is a remainder.
local function tdiv(a, b)
  local q = a // b
  if a % b ~= 0 and (a < 0) ~= (b < 0) then q = q + 1 end
  return q
end

-- Lua has no unsigned division: halve, divide, then correct the last bit.
local function udiv(a, b)
  if b < 0 then return math.ult(a, b) and 0 or 1 end
  local q = ((a >> 1) // b) << 1
  if not math.ult(a - q * b, b) then q = q + 1 end
  return q
end

local function mulhu(a, b)
  local a0, a1, b0, b1 = a & M32, a >> 32, b & M32, b >> 32
  local p00, p01, p10 = a0 * b0, a0 * b1, a1 * b0
  local mid = (p00 >> 32) + (p01 & M32) + (p10 & M32)
  return a1 * b1 + (p01 >> 32) + (p10 >> 32) + (mid >> 32)
end

local function mulv(a, b)
  if b == 0 then return false end
  if b == -1 then return a == MIN end
  local r = a * b
  return r % b ~= 0 or r // b ~= a
end

local function bool(c) return c and 1 or 0 end

local OPS = {
  add = function(a, b) return a + b end,
  sub = function(a, b) return a - b end,
  mul = function(a, b) return a * b end,
  div = tdiv,
  mod = function(a, b) return a - b * tdiv(a, b) end,
  fdiv = function(a, b) return a // b end,
  fmod = function(a, b) return a % b end,
  udiv = udiv,
  umod = function(a, b) return a - b * udiv(a, b) end,
  ["and"] = function(a, b) return a & b end,
  ["or"] = function(a, b) return a | b end,
  xor = function(a, b) return a ~ b end,
  shl = function(a, b) return a << (b & 63) end,
  shr = function(a, b) return a >> (b & 63) end,
  sar = function(a, b)
    local n = b & 63
    return (a >> n) | (a < 0 and ~(-1 >> n) or 0)
  end,
  rotl = function(a, b)
    local n = b & 63
    return (a << n) | (a >> (64 - n))
  end,
  lt = function(a, b) return bool(a < b) end,
  ult = function(a, b) return bool(math.ult(a, b)) end,
  mulhu = mulhu,
  mulhs = function(a, b)
    return mulhu(a, b) - (a < 0 and b or 0) - (b < 0 and a or 0)
  end,
  addv = function(a, b)
    local r = a + b
    return bool((a ~ r) & (b ~ r) < 0)
  end,
  subv = function(a, b)
    local r = a - b
    return bool((a ~ b) & (a ~ r) < 0)
  end,
  mulv = function(a, b) return bool(mulv(a, b)) end,
}
local DIVS = { div = true, mod = true, fdiv = true, fmod = true, udiv = true, umod = true }

local function run(line)
  local st, n = {}, 0
  for tok in line:gmatch("%S+") do
    local f = OPS[tok]
    if f then
      local a, b = st[n - 1], st[n]
      if b == 0 and DIVS[tok] then return "error" end
      n = n - 1
      st[n] = f(a, b)
    elseif tok == "neg" then st[n] = -st[n]
    elseif tok == "not" then st[n] = ~st[n]
    elseif tok == "dup" then n = n + 1; st[n] = st[n - 1]
    elseif tok == "drop" then n = n - 1
    elseif tok == "swap" then st[n], st[n - 1] = st[n - 1], st[n]
    elseif tok == "over" then n = n + 1; st[n] = st[n - 2]
    else n = n + 1; st[n] = parse(tok)
    end
  end
  return string.format("%d %u %016x", st[n], st[n], st[n])
end

local count = tonumber(io.read("l"))
local out = {}
for i = 1, count do out[i] = run(io.read("l")) end
io.write(table.concat(out, "\n"), "\n")
