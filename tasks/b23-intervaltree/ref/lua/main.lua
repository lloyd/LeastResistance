local function h(n) return n and n.h or 0 end

local function cmp(n, lo, hi)
  if lo ~= n.lo then return lo - n.lo end
  return hi - n.hi
end

local function fix(n)
  n.h = 1 + math.max(h(n.l), h(n.r))
  n.max = math.max(n.hi, n.l and n.l.max or n.hi, n.r and n.r.max or n.hi)
end

local function rot_right(n)
  local x = n.l
  n.l, x.r = x.r, n
  fix(n)
  fix(x)
  return x
end

local function rot_left(n)
  local x = n.r
  n.r, x.l = x.l, n
  fix(n)
  fix(x)
  return x
end

local function balance(n)
  fix(n)
  local b = h(n.l) - h(n.r)
  if b > 1 then
    if h(n.l.l) < h(n.l.r) then n.l = rot_left(n.l) end
    return rot_right(n)
  elseif b < -1 then
    if h(n.r.r) < h(n.r.l) then n.r = rot_right(n.r) end
    return rot_left(n)
  end
  return n
end

local function insert(n, lo, hi)
  if not n then return { lo = lo, hi = hi, max = hi, h = 1 } end
  if cmp(n, lo, hi) < 0 then n.l = insert(n.l, lo, hi) else n.r = insert(n.r, lo, hi) end
  return balance(n)
end

local function remove(n, lo, hi)
  local c = cmp(n, lo, hi)
  if c < 0 then
    n.l = remove(n.l, lo, hi)
  elseif c > 0 then
    n.r = remove(n.r, lo, hi)
  elseif not n.l then
    return n.r
  elseif not n.r then
    return n.l
  else
    local s = n.r
    while s.l do s = s.l end
    n.lo, n.hi = s.lo, s.hi
    n.r = remove(n.r, s.lo, s.hi)
  end
  return balance(n)
end

local function contains(n, lo, hi)
  while n do
    local c = cmp(n, lo, hi)
    if c == 0 then return true end
    n = c < 0 and n.l or n.r
  end
  return false
end

local function query(n, a, b, out)
  if not n or n.max < a then return out end
  query(n.l, a, b, out)
  if n.lo <= b then
    if n.hi >= a then out[#out + 1] = n.lo .. "," .. n.hi end
    query(n.r, a, b, out)
  end
  return out
end

local function pre(n, out)
  if n then
    out[#out + 1] = n.lo .. "," .. n.hi .. "," .. n.max
    pre(n.l, out)
    pre(n.r, out)
  end
  return out
end

local root, size, out = nil, 0, {}
io.read("l")
for line in io.lines() do
  local op, x, y = line:match("^(%a+) ?(%S*) ?(%S*)")
  x, y = tonumber(x), tonumber(y)
  if op == "insert" or op == "delete" then
    local has = contains(root, x, y)
    if op == "insert" then
      if not has then root, size = insert(root, x, y), size + 1 end
      out[#out + 1] = has and "exists" or "added"
    else
      if has then root, size = remove(root, x, y), size - 1 end
      out[#out + 1] = has and "deleted" or "missing"
    end
  elseif op == "stab" or op == "overlap" then
    local res = query(root, x, y or x, {})
    out[#out + 1] = #res > 0 and table.concat(res, " ") or "none"
  elseif op == "size" then
    out[#out + 1] = size
  elseif op == "dump" then
    out[#out + 1] = table.concat(pre(root, { "tree:" }), " ")
  end
end
io.write(table.concat(out, "\n"), "\n")
