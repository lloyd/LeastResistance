local n, q = io.read("n", "n")
local log = 1
while 1 << log < n do log = log + 1 end
local size = 1 << log
local sm, mn, tset, tval, len = {}, {}, {}, {}, {}
for k = 1, 2 * size - 1 do
  sm[k], mn[k], tset[k], tval[k] = 0, math.maxinteger, false, 0
end
len[1] = size
for k = 2, 2 * size - 1 do len[k] = len[k // 2] // 2 end
for i = 0, n - 1 do
  local x = io.read("n")
  sm[size + i], mn[size + i] = x, x
end

local function pull(k)
  sm[k] = sm[2 * k] + sm[2 * k + 1]
  mn[k] = math.min(mn[2 * k], mn[2 * k + 1])
end
for k = size - 1, 1, -1 do pull(k) end

local function apply(k, set, v)
  if set then
    sm[k], mn[k], tset[k], tval[k] = v * len[k], v, true, v
  else
    sm[k], mn[k], tval[k] = sm[k] + v * len[k], mn[k] + v, tval[k] + v
  end
end

local function push(k)
  if tset[k] or tval[k] ~= 0 then
    apply(2 * k, tset[k], tval[k])
    apply(2 * k + 1, tset[k], tval[k])
    tset[k], tval[k] = false, 0
  end
end

local out = {}
io.read("l")
for _ = 1, q do
  local op, a, b, v = io.read("l"):match("(%a+) (%d+) (%d+) ?(%S*)")
  local l, r = tonumber(a) + size, tonumber(b) + 1 + size
  for i = log, 1, -1 do
    push(l >> i)
    push((r - 1) >> i)
  end
  if op == "add" or op == "set" then
    local l0, r0, set, x = l, r, op == "set", tonumber(v)
    while l < r do
      if l & 1 == 1 then
        apply(l, set, x)
        l = l + 1
      end
      if r & 1 == 1 then
        r = r - 1
        apply(r, set, x)
      end
      l, r = l >> 1, r >> 1
    end
    for i = 1, log do
      if (l0 >> i) << i < l0 then pull(l0 >> i) end
      if (((r0 - 1) >> i) + 1) << i > r0 then pull((r0 - 1) >> i) end
    end
  else
    local s, m = 0, math.maxinteger
    while l < r do
      if l & 1 == 1 then
        s, m, l = s + sm[l], math.min(m, mn[l]), l + 1
      end
      if r & 1 == 1 then
        r = r - 1
        s, m = s + sm[r], math.min(m, mn[r])
      end
      l, r = l >> 1, r >> 1
    end
    out[#out + 1] = op == "sum" and s or m
  end
end
io.write(table.concat(out, "\n"), "\n")
