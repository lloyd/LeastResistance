local cap, q = io.read("n", "n")
io.read("l")
-- Node 0 is the sentinel: nxt[0] is the most recently used entry, prv[0] the least.
local keys, vals, prv, nxt = {}, {}, { [0] = 0 }, { [0] = 0 }
local where, size, n, out = {}, 0, 0, {}

local function unlink(i)
  nxt[prv[i]], prv[nxt[i]] = nxt[i], prv[i]
end

local function to_front(i)
  prv[i], nxt[i] = 0, nxt[0]
  prv[nxt[0]] = i
  nxt[0] = i
end

local function evict()
  while size > cap do
    local i = prv[0]
    unlink(i)
    where[keys[i]] = nil
    size = size - 1
    out[#out + 1] = string.format("evict %d %d", keys[i], vals[i])
  end
end

for _ = 1, q do
  local op, a, b = io.read("l"):match("(%a+) ?(%S*) ?(%S*)")
  local k = tonumber(a)
  if op == "put" then
    local i = where[k]
    if i then
      unlink(i)
    else
      n, size = n + 1, size + 1
      i = n
      where[k], keys[i] = i, k
    end
    vals[i] = tonumber(b)
    to_front(i)
    evict()
  elseif op == "cap" then
    cap = k
    evict()
  elseif op == "dump" then
    local parts, i = { "cache:" }, nxt[0]
    while i ~= 0 do
      parts[#parts + 1] = keys[i] .. "=" .. vals[i]
      i = nxt[i]
    end
    out[#out + 1] = table.concat(parts, " ")
  else
    local i = where[k]
    if not i then
      out[#out + 1] = "miss"
    elseif op == "del" then
      unlink(i)
      where[k], size = nil, size - 1
      out[#out + 1] = "deleted"
    else
      if op == "add" then vals[i] = vals[i] + tonumber(b) end
      if op ~= "peek" then
        unlink(i)
        to_front(i)
      end
      out[#out + 1] = vals[i]
    end
  end
end
if #out > 0 then io.write(table.concat(out, "\n"), "\n") end
