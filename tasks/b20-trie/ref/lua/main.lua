local function node() return { kids = {}, count = 0, n = 0, word = false } end
local root, nodes, out = node(), 1, {}

local function find(p)
  local n = root
  for i = 1, #p do
    n = n.kids[p:sub(i, i)]
    if not n then return nil end
  end
  return n
end

local function remove(p, k)
  local n = root
  for i = 1, #p do
    local ch = p:sub(i, i)
    n.count = n.count - k
    local c = n.kids[ch]
    if c.count == k then
      local stack = { c }
      while #stack > 0 do
        local m = table.remove(stack)
        nodes = nodes - 1
        for _, x in pairs(m.kids) do stack[#stack + 1] = x end
      end
      n.kids[ch] = nil
      n.n = n.n - 1
      return
    end
    n = c
  end
  n.count = n.count - k
  n.word = false
end

local function ser(n, parts)
  for b = 97, 122 do
    local ch = string.char(b)
    local c = n.kids[ch]
    if c then
      parts[#parts + 1] = c.word and ch .. "*" or ch
      if c.n > 0 then
        parts[#parts + 1] = "("
        ser(c, parts)
        parts[#parts + 1] = ")"
      end
    end
  end
  return parts
end

io.read("l")
for line in io.lines() do
  local op, a, b = line:match("^(%a+) ?(%S*) ?(%S*)")
  if op == "insert" then
    local f = find(a)
    if f and f.word then
      out[#out + 1] = "exists"
    else
      local n = root
      for i = 1, #a do
        local ch = a:sub(i, i)
        n.count = n.count + 1
        if not n.kids[ch] then
          n.kids[ch] = node()
          n.n = n.n + 1
          nodes = nodes + 1
        end
        n = n.kids[ch]
      end
      n.count = n.count + 1
      n.word = true
      out[#out + 1] = "added"
    end
  elseif op == "delete" then
    local f = find(a)
    if f and f.word then
      remove(a, 1)
      out[#out + 1] = "deleted"
    else
      out[#out + 1] = "missing"
    end
  elseif op == "prune" or op == "count" then
    local f = find(a)
    local k = f and f.count or 0
    if op == "prune" and k > 0 then
      if a == "" then
        root, nodes = node(), 1
      else
        remove(a, k)
      end
    end
    out[#out + 1] = k
  elseif op == "list" then
    local k, f, words = tonumber(a), find(b), {}
    local stack = f and { { f, b } } or {}
    while #stack > 0 and #words < k do
      local m, s = table.unpack(table.remove(stack))
      if m.word then words[#words + 1] = s end
      for c = 122, 97, -1 do
        local ch = string.char(c)
        if m.kids[ch] then stack[#stack + 1] = { m.kids[ch], s .. ch } end
      end
    end
    out[#out + 1] = #words > 0 and table.concat(words, " ") or "none"
  elseif op == "nodes" then
    out[#out + 1] = nodes
  elseif op == "dump" then
    out[#out + 1] = ("trie: " .. table.concat(ser(root, {}))):gsub(" $", "")
  end
end
io.write(table.concat(out, "\n"), "\n")
