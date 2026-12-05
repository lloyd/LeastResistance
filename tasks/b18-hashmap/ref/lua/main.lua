-- Lua integers are 64-bit two's complement, so mix64 wraps exactly as specified.
local function mix64(x)
  local z = x + 0x9E3779B97F4A7C15
  z = (z ~ (z >> 30)) * 0xBF58476D1CE4E5B9
  z = (z ~ (z >> 27)) * 0x94D049BB133111EB
  return z ~ (z >> 31)
end

-- state: 0 empty, 1 tombstone, 2 live; slots are 1-based.
local m, live, tomb = 8, 0, 0
local state, keys, vals = {}, {}, {}
for i = 1, m do state[i] = 0 end

local function place(st, ks, vs, size, k, v)
  local i, j = mix64(k) & (size - 1), 0
  while st[i + 1] ~= 0 do
    j = j + 1
    i = (i + j) & (size - 1)
  end
  st[i + 1], ks[i + 1], vs[i + 1] = 2, k, v
end

local out = {}
for _ = 1, io.read("n", "l") do
  local op, a, b = io.read("l"):match("(%a+) ?(%S*) ?(%S*)")
  if op == "dump" then
    local cells = {}
    for i = 1, m do
      cells[i] = state[i] == 0 and "." or state[i] == 1 and "#" or keys[i] .. "=" .. vals[i]
    end
    out[#out + 1] = string.format("size %d live %d tomb %d: %s", m, live, tomb, table.concat(cells, " "))
  else
    local k = tonumber(a)
    local i, j, first = mix64(k) & (m - 1), 0, nil
    while state[i + 1] ~= 0 and not (state[i + 1] == 2 and keys[i + 1] == k) do
      if state[i + 1] == 1 and not first then first = i end
      j = j + 1
      i = (i + j) & (m - 1)
    end
    local found = state[i + 1] == 2
    if op == "get" then
      out[#out + 1] = found and vals[i + 1] or "missing"
    elseif op == "del" then
      if found then state[i + 1], live, tomb = 1, live - 1, tomb + 1 end
      out[#out + 1] = found and "deleted" or "missing"
    elseif found then
      vals[i + 1] = b
      out[#out + 1] = "updated"
    else
      if 4 * (live + tomb + 1) > 3 * m then
        local size = 8
        while size < 2 * (live + 1) do size = size * 2 end
        local st, ks, vs = {}, {}, {}
        for x = 1, size do st[x] = 0 end
        for x = 1, m do
          if state[x] == 2 then place(st, ks, vs, size, keys[x], vals[x]) end
        end
        place(st, ks, vs, size, k, b)
        state, keys, vals, m, tomb = st, ks, vs, size, 0
      else
        if first then i, tomb = first, tomb - 1 end
        state[i + 1], keys[i + 1], vals[i + 1] = 2, k, b
      end
      live = live + 1
      out[#out + 1] = "inserted"
    end
  end
end
io.write(table.concat(out, "\n"), "\n")
