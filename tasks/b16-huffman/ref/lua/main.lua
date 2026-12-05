local mode = io.read("l")
local syms, weight = {}, {}
local text
if mode == "encode" then
  text = io.read("l")
  local count = {}
  for i = 1, #text do
    local b = text:byte(i)
    count[b] = (count[b] or 0) + 1
  end
  for b = 32, 126 do
    if count[b] then
      syms[#syms + 1], weight[#weight + 1] = b, count[b]
    end
  end
else
  for _ = 1, tonumber(io.read("l")) do
    local b, f = io.read("n", "n")
    syms[#syms + 1], weight[#weight + 1] = b, f
  end
end
local m = #syms
local kids, live = {}, {}
for i = 1, m do live[i] = i end
-- live stays in id order, so the first minimum found has the smallest id.
local function take_min()
  local best = 1
  for i = 2, #live do
    if weight[live[i]] < weight[live[best]] then best = i end
  end
  return table.remove(live, best)
end
while #live > 1 do
  local x = take_min()
  local y = take_min()
  weight[#weight + 1] = weight[x] + weight[y]
  kids[#weight] = { x, y }
  live[#live + 1] = #weight
end
local code = { [#weight] = m == 1 and "0" or "" }
for node = #weight, m + 1, -1 do
  code[kids[node][1]] = code[node] .. "0"
  code[kids[node][2]] = code[node] .. "1"
end

if mode == "encode" then
  local val, len, index = {}, {}, {}
  io.write(m, "\n")
  for i = 1, m do
    io.write(syms[i], " ", weight[i], " ", code[i], "\n")
    index[syms[i]], val[i], len[i] = i, tonumber(code[i], 2), #code[i]
  end
  local hex, acc, nb, total = {}, 0, 0, 0
  for p = 1, #text do
    local i = index[text:byte(p)]
    acc, nb, total = (acc << len[i]) | val[i], nb + len[i], total + len[i]
    while nb >= 8 do
      nb = nb - 8
      hex[#hex + 1] = string.format("%02x", (acc >> nb) & 255)
    end
    acc = acc & ((1 << nb) - 1)
  end
  if nb > 0 then hex[#hex + 1] = string.format("%02x", (acc << (8 - nb)) & 255) end
  io.write(total, "\n", table.concat(hex), "\n")
else
  local nbits = io.read("n", "l")
  local hex = io.read("l")
  local out, root = {}, #weight
  local node = root
  for i = 0, nbits - 1 do
    local bit = (tonumber(hex:sub(i // 4 + 1, i // 4 + 1), 16) >> (3 - i % 4)) & 1
    if m == 1 then
      out[#out + 1] = string.char(syms[1])
    else
      node = kids[node][bit + 1]
      if node <= m then
        out[#out + 1] = string.char(syms[node])
        node = root
      end
    end
  end
  io.write(table.concat(out), "\n")
end
