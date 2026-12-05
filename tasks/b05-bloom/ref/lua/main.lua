local m, k, q = io.read("n", "n", "n", "l")

-- Lua integers are 64-bit two's complement: + and * wrap as specified, but % is
-- signed, so the unsigned remainder is assembled from the two 32-bit halves.
local function positions(word)
  local h1 = 0xCBF29CE484222325
  for i = 1, #word do h1 = (h1 ~ word:byte(i)) * 0x100000001B3 end
  local z = h1 + 0x9E3779B97F4A7C15
  z = (z ~ (z >> 30)) * 0xBF58476D1CE4E5B9
  z = (z ~ (z >> 27)) * 0x94D049BB133111EB
  local h2 = z ~ (z >> 31) | 1
  local ps, x = {}, h1
  for i = 1, k do
    ps[i] = ((x >> 32) % m * ((1 << 32) % m) + (x & 0xFFFFFFFF)) % m
    x = x + h2
  end
  return ps
end

local bits, ones, out = {}, 0, {}
for i = 0, (m + 7) // 8 - 1 do bits[i] = 0 end
for _ = 1, q do
  local op, word = io.read("l"):match("(%a+) ?(%w*)")
  if op == "add" then
    local new = 0
    for _, p in ipairs(positions(word)) do
      if bits[p >> 3] >> (p & 7) & 1 == 0 then
        bits[p >> 3] = bits[p >> 3] | 1 << (p & 7)
        new = new + 1
      end
    end
    ones = ones + new
    out[#out + 1] = new
  elseif op == "query" then
    local hit = "maybe"
    for _, p in ipairs(positions(word)) do
      if bits[p >> 3] >> (p & 7) & 1 == 0 then hit = "no" end
    end
    out[#out + 1] = hit
  elseif op == "count" then
    out[#out + 1] = ones
  else
    local hex = {}
    for i = 0, #bits do hex[i + 1] = string.format("%02x", bits[i]) end
    out[#out + 1] = table.concat(hex)
  end
end
io.write(table.concat(out, "\n"), "\n")
