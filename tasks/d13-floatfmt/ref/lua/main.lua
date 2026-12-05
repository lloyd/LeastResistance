-- tonumber reads "-0" or "9007199254740993" as integers, which lose the sign of zero
-- or keep digits a double cannot hold; an exponent forces a correctly rounded float.
local function num(s)
  if not s:find("[eE]") then s = s .. "e0" end
  return tonumber(s)
end

local function inf_text(x)
  if x == math.huge then return "inf" elseif x == -math.huge then return "-inf" end
end

local function signbit(x)
  return string.unpack("<i8", string.pack("<d", x)) < 0
end

local function roundtrips(d, e, a)
  return tonumber(d .. "e" .. (e - #d + 1)) == a
end

local function bump(d, e, up)
  local t = {}
  for i = 1, #d do t[i] = d:byte(i) - 48 end
  local i = #t
  if up then
    while i >= 1 and t[i] == 9 do t[i] = 0; i = i - 1 end
    if i == 0 then t[1] = 1; e = e + 1 else t[i] = t[i] + 1 end
  else
    while t[i] == 0 do t[i] = 9; i = i - 1 end
    t[i] = t[i] - 1
    if t[1] == 0 then return string.rep("9", #d), e - 1 end
  end
  return table.concat(t), e
end

-- Lua has no shortest round-trip printing. %.*e gives the nearest n-digit decimal;
-- when it misses, at a power of two the round-trip interval is lopsided and the
-- neighbour on the other side may still hit.
local function shortest(a)
  for n = 1, 17 do
    local s = string.format("%." .. (n - 1) .. "e", a)
    local d, e = s:sub(1, 1) .. s:sub(3, n + 1), tonumber(s:match("e([-+]%d+)"))
    if roundtrips(d, e, a) then return d, e end
    for _, up in ipairs({ false, true }) do
      local d2, e2 = bump(d, e, up)
      if roundtrips(d2, e2, a) then return d2, e2 end
    end
  end
end

local function short(x)
  local inf = inf_text(x)
  if inf then return inf end
  local sign = signbit(x) and "-" or ""
  if x == 0 then return sign .. "0" end
  local d, p = shortest(math.abs(x))
  d = d:gsub("0+$", "")
  local n = #d
  if p < -5 or p > 14 then
    local rest = n > 1 and "." .. d:sub(2) or ""
    return string.format("%s%s%se%s%d", sign, d:sub(1, 1), rest, p < 0 and "-" or "+", math.abs(p))
  elseif p >= n - 1 then
    return sign .. d .. string.rep("0", p - n + 1)
  elseif p >= 0 then
    return sign .. d:sub(1, p + 1) .. "." .. d:sub(p + 2)
  end
  return sign .. "0." .. string.rep("0", -p - 1) .. d
end

local function next_up(x)
  if x == math.huge then return x end
  if x == 0 then return string.unpack("<d", string.pack("<i8", 1)) end
  local b = string.unpack("<i8", string.pack("<d", x))
  b = b < 0 and b - 1 or b + 1
  return (string.unpack("<d", string.pack("<i8", b)))
end

local function run(line)
  local op, a, b = line:match("^(%a+) (%S+) ?(%S*)$")
  local x = num(a)
  if op == "short" then return short(x)
  elseif op == "fix" then return inf_text(x) or string.format("%." .. b .. "f", x)
  elseif op == "sci" then return inf_text(x) or string.format("%." .. b .. "e", x)
  elseif op == "bits" then return string.format("%016x", string.unpack("<i8", string.pack("<d", x)))
  elseif op == "next" then return short(next_up(x))
  elseif op == "add" then return short(x + num(b))
  end
  return short(x * num(b))
end

local n = tonumber(io.read("l"))
local out = {}
for i = 1, n do out[i] = run(io.read("l")) end
io.write(table.concat(out, "\n"), "\n")
