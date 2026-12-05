local GOLDEN = 0x9E3779B97F4A7C15

-- Lua integers are 64-bit two's complement: + and * wrap as specified.
local function mix64(x)
  local z = x + GOLDEN
  z = (z ~ (z >> 30)) * 0xBF58476D1CE4E5B9
  z = (z ~ (z >> 27)) * 0x94D049BB133111EB
  return z ~ (z >> 31)
end

-- A seed above 2^63 - 1 would become a float through tonumber, so wrap it digit by digit.
local function parse_u64(s)
  local v = 0
  for i = 1, #s do v = v * 10 + s:byte(i) - 48 end
  return v
end

local d, w, seed, mode, q = io.read("l"):match("(%d+) (%d+) (%d+) (%a+) (%d+)")
d, w, seed = tonumber(d), tonumber(w), parse_u64(seed)
-- % is signed, so the unsigned remainder is assembled from the two 32-bit halves.
local high = (1 << 32) % w
local function col(x) return ((x >> 32) % w * high + (x & 0xFFFFFFFF)) % w + 1 end

local seeds, rows = {}, {}
for j = 1, d do
  seeds[j] = mix64(seed + (j - 1) * GOLDEN)
  rows[j] = {}
  for c = 1, w do rows[j][c] = 0 end
end
local out, cols = {}, {}
for _ = 1, tonumber(q) do
  local op, a, b = io.read("l"):match("(%a+) ?(%d*) ?(%d*)")
  if op == "dump" then
    for j = 1, d do out[#out + 1] = table.concat(rows[j], " ") end
  else
    local x, est = tonumber(a), math.maxinteger
    for j = 1, d do
      cols[j] = col(mix64(x ~ seeds[j]))
      est = math.min(est, rows[j][cols[j]])
    end
    if op == "est" then
      out[#out + 1] = est
    elseif mode == "plain" then
      for j = 1, d do rows[j][cols[j]] = rows[j][cols[j]] + tonumber(b) end
    else
      for j = 1, d do rows[j][cols[j]] = math.max(rows[j][cols[j]], est + tonumber(b)) end
    end
  end
end
io.write(table.concat(out, "\n"), "\n")
