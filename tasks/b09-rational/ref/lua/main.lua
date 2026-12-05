local function gcd(a, b)
  a = math.abs(a)
  while b ~= 0 do a, b = b, a % b end
  return a
end

local function parse(s)
  local n, d = s:match("(-?%d+)/(-?%d+)")
  n, d = math.tointeger(tonumber(n)), math.tointeger(tonumber(d))
  local g = gcd(n, math.abs(d))
  if d < 0 then return -n // g, -d // g end
  return n // g, d // g
end

local function add(a, b, c, d)
  local g = gcd(b, d)
  local t = a * (d // g) + c * (b // g)
  local h = gcd(t, g)
  return t // h, b // g * (d // h)
end

local function mul(a, b, c, d)
  local g1, g2 = gcd(a, d), gcd(c, b)
  return a // g1 * (c // g2), b // g2 * (d // g1)
end

local function run(op, s1, s2)
  local a, b = parse(s1)
  if op == "floor" then return tostring(a // b) end
  if op == "cf" then
    local qs = {}
    while b ~= 0 do
      qs[#qs + 1] = a // b
      a, b = b, a % b
    end
    if #qs == 1 then return "[" .. qs[1] .. "]" end
    return "[" .. qs[1] .. "; " .. table.concat(qs, ", ", 2) .. "]"
  end
  local c, d = parse(s2)
  local n, m
  if op == "div" then
    if c == 0 then return "division by zero" end
    if c < 0 then c, d = -c, -d end
    n, m = mul(a, b, d, c)
  elseif op == "mul" then
    n, m = mul(a, b, c, d)
  else
    n, m = add(a, b, op == "add" and c or -c, d)
  end
  if op == "cmp" then return n < 0 and "<" or n > 0 and ">" or "=" end
  return n .. "/" .. m
end

local out = {}
io.read("l")
for line in io.lines() do
  local op, s1, s2 = line:match("(%a+) (%S+) ?(%S*)")
  if op then out[#out + 1] = run(op, s1, s2) end
end
io.write(table.concat(out, "\n"), "\n")
