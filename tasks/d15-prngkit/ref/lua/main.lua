-- Lua integers are 64-bit two's complement: + and * wrap and >> is logical, as specified.
local M32 = 0xFFFFFFFF
local JUMP = { 0x180EC6D33CFD0ABA, 0xD5A61266F0C9392C, 0xA9582618E03FC9AA, 0x39ABDC4529B1661C }

local function rotl(x, k) return (x << k) | (x >> (64 - k)) end

-- tonumber would turn a seed above 2^63 - 1 into a float; accumulating digits wraps instead.
local function parse_word(s)
  local v = 0
  for i = 1, #s do v = v * 10 + (s:byte(i) - 48) end
  return v
end

local function fnv(text)
  local h = 0xCBF29CE484222325
  for i = 1, #text do h = (h ~ text:byte(i)) * 0x100000001B3 end
  return h
end

-- Lua's // and % are signed; unsigned remainder halves, divides, then corrects.
local function umod(a, b)
  if b < 0 then return math.ult(a, b) and a or a - b end
  local q = ((a >> 1) // b) << 1
  local r = a - q * b
  if not math.ult(r, b) then r = r - b end
  return r
end

local function mulhi(a, b)
  local a0, a1, b0, b1 = a & M32, a >> 32, b & M32, b >> 32
  local p00, p01, p10 = a0 * b0, a0 * b1, a1 * b0
  local mid = (p00 >> 32) + (p01 & M32) + (p10 & M32)
  return a1 * b1 + (p01 >> 32) + (p10 >> 32) + (mid >> 32)
end

local s = {}

local function seed(x)
  for i = 1, 4 do
    x = x + 0x9E3779B97F4A7C15
    local z = (x ~ (x >> 30)) * 0xBF58476D1CE4E5B9
    z = (z ~ (z >> 27)) * 0x94D049BB133111EB
    s[i] = z ~ (z >> 31)
  end
end

local function next_word()
  local result = rotl(s[2] * 5, 7) * 9
  local t = s[2] << 17
  s[3] = s[3] ~ s[1]
  s[4] = s[4] ~ s[2]
  s[2] = s[2] ~ s[3]
  s[1] = s[1] ~ s[4]
  s[3] = s[3] ~ t
  s[4] = rotl(s[4], 45)
  return result
end

local function jump()
  local a = { 0, 0, 0, 0 }
  for _, word in ipairs(JUMP) do
    for b = 0, 63 do
      if (word >> b) & 1 == 1 then
        for i = 1, 4 do a[i] = a[i] ~ s[i] end
      end
      next_word()
    end
  end
  for i = 1, 4 do s[i] = a[i] end
end

local function range(lo, hi)
  local span = hi - lo + 1
  if span == 0 then return next_word() end
  local x = next_word()
  local low = x * span
  if math.ult(low, span) then
    local t = umod(-span, span)
    while math.ult(low, t) do
      x = next_word()
      low = x * span
    end
  end
  return lo + mulhi(x, span)
end

seed(parse_word(io.read("l")))
local n = tonumber(io.read("l"))
local out = {}
for _ = 1, n do
  local line = io.read("l")
  local op, arg = line:match("^(%a+) ?(.*)$")
  if op == "next" then
    local r = {}
    for i = 1, tonumber(arg) do r[i] = next_word() end
    out[#out + 1] = table.concat(r, " ")
  elseif op == "hash" then
    out[#out + 1] = string.format("%u", fnv(arg))
  elseif op == "reseed" then
    seed(fnv(arg))
  elseif op == "jump" then
    jump()
  elseif op == "range" then
    local lo, hi = arg:match("(%S+) (%S+)")
    out[#out + 1] = range(math.tointeger(tonumber(lo)), math.tointeger(tonumber(hi)))
  else
    local k, a = tonumber(arg), {}
    for i = 1, k do a[i] = i - 1 end
    for i = k - 1, 1, -1 do
      local j = range(0, i)
      a[i + 1], a[j + 1] = a[j + 1], a[i + 1]
    end
    out[#out + 1] = table.concat(a, " ")
  end
end
io.write(table.concat(out, "\n"), "\n")
