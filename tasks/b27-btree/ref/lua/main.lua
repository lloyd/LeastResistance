local t, q = io.read("n", "n")
io.read("l")
local root = {keys = {}, kids = {}}

local function below(x, k)
  local i = 1
  while i <= #x.keys and x.keys[i] < k do i = i + 1 end
  return i
end

local function find(k)
  local x = root
  while true do
    local i = below(x, k)
    if x.keys[i] == k then return true end
    if #x.kids == 0 then return false end
    x = x.kids[i]
  end
end

local function split(x, j)
  local c = x.kids[j]
  local r = {keys = table.move(c.keys, t + 1, 2 * t - 1, 1, {}), kids = {}}
  if #c.kids > 0 then
    table.move(c.kids, t + 1, 2 * t, 1, r.kids)
    for i = 2 * t, t + 1, -1 do c.kids[i] = nil end
  end
  table.insert(x.keys, j, c.keys[t])
  table.insert(x.kids, j + 1, r)
  for i = 2 * t - 1, t, -1 do c.keys[i] = nil end
end

local function insert(k)
  if #root.keys == 2 * t - 1 then
    root = {keys = {}, kids = {root}}
    split(root, 1)
  end
  local x = root
  while #x.kids > 0 do
    local j = below(x, k)
    if #x.kids[j].keys == 2 * t - 1 then
      split(x, j)
      if k > x.keys[j] then j = j + 1 end
    end
    x = x.kids[j]
  end
  table.insert(x.keys, below(x, k), k)
end

local function merge(x, j)
  local a, b = x.kids[j], x.kids[j + 1]
  a.keys[#a.keys + 1] = table.remove(x.keys, j)
  table.move(b.keys, 1, #b.keys, #a.keys + 1, a.keys)
  table.move(b.kids, 1, #b.kids, #a.kids + 1, a.kids)
  table.remove(x.kids, j + 1)
  return a
end

local function remove(k)
  local x = root
  while true do
    local j = below(x, k)
    if x.keys[j] == k then
      if #x.kids == 0 then
        table.remove(x.keys, j)
        break
      end
      local y, z = x.kids[j], x.kids[j + 1]
      if #y.keys >= t then
        local w = y
        while #w.kids > 0 do w = w.kids[#w.kids] end
        k = w.keys[#w.keys]
        x.keys[j] = k
        x = y
      elseif #z.keys >= t then
        local w = z
        while #w.kids > 0 do w = w.kids[1] end
        k = w.keys[1]
        x.keys[j] = k
        x = z
      else
        x = merge(x, j)
      end
    else
      local c = x.kids[j]
      if #c.keys == t - 1 then
        local l, r = x.kids[j - 1], x.kids[j + 1]
        if l and #l.keys >= t then
          table.insert(c.keys, 1, x.keys[j - 1])
          x.keys[j - 1] = table.remove(l.keys)
          if #l.kids > 0 then table.insert(c.kids, 1, table.remove(l.kids)) end
        elseif r and #r.keys >= t then
          c.keys[#c.keys + 1] = x.keys[j]
          x.keys[j] = table.remove(r.keys, 1)
          if #r.kids > 0 then c.kids[#c.kids + 1] = table.remove(r.kids, 1) end
        else
          c = merge(x, r and j or j - 1)
        end
      end
      x = c
    end
  end
  if #root.keys == 0 and #root.kids > 0 then root = root.kids[1] end
end

local out = {}
for _ = 1, q do
  local op, arg = io.read("l"):match("(%a+) ?(%S*)")
  local k = tonumber(arg)
  if op == "dump" then
    local parts, st = {}, {root}
    while #st > 0 do
      local x = table.remove(st)
      parts[#parts + 1] = "[" .. table.concat(x.keys, " ") .. "]"
      for i = #x.kids, 1, -1 do st[#st + 1] = x.kids[i] end
    end
    out[#out + 1] = table.concat(parts, " ")
  elseif op == "find" then
    out[#out + 1] = find(k) and "yes" or "no"
  elseif op == "insert" and not find(k) then
    insert(k)
  elseif op == "delete" and find(k) then
    remove(k)
  end
end
io.write(table.concat(out, "\n"), "\n")
