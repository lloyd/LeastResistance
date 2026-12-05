local qbits, rbits, ops = io.read("n", "n", "n", "l")
local n = 1 << qbits

-- Lua integers are 64-bit two's complement and >> is logical, so mix64 is exact.
local function fingerprint(key)
  local z = key + 0x9E3779B97F4A7C15
  z = (z ~ (z >> 30)) * 0xBF58476D1CE4E5B9
  z = (z ~ (z >> 27)) * 0x94D049BB133111EB
  local fp = (z ~ (z >> 31)) >> (64 - qbits - rbits)
  return fp >> rbits, fp & ((1 << rbits) - 1)
end

local function nxt(i) return (i + 1) & (n - 1) end

local Filter = {}
Filter.__index = Filter

function Filter.new()
  local f = setmetatable({ count = 0, occ = {}, cont = {}, shf = {}, rem = {} }, Filter)
  for i = 0, n - 1 do f.occ[i], f.cont[i], f.shf[i], f.rem[i] = 0, 0, 0, 0 end
  return f
end

function Filter:used(i)
  return self.occ[i] | self.cont[i] | self.shf[i] ~= 0
end

function Filter:run_start(x)
  local b = x
  while self.shf[b] == 1 do b = (b - 1) & (n - 1) end
  local s = b
  while b ~= x do
    repeat s = nxt(s) until self.cont[s] == 0
    repeat b = nxt(b) until self.occ[b] == 1
  end
  return s
end

function Filter:lookup(x, v)
  if self.occ[x] == 0 then return false end
  local p = self:run_start(x)
  repeat
    if self.rem[p] == v then return true end
    p = nxt(p)
  until self.cont[p] == 0
  return false
end

function Filter:insert(x, v)
  if not self:used(x) then
    self.occ[x], self.rem[x], self.count = 1, v, self.count + 1
    return true
  end
  local had = self.occ[x] == 1
  self.occ[x] = 1
  local s = self:run_start(x)
  local p = s
  if had then
    while self.rem[p] < v and self.cont[nxt(p)] == 1 do p = nxt(p) end
    if self.rem[p] == v then return false end
    if self.rem[p] < v then p = nxt(p) end
  end
  local rem, cont, shf, i = v, (had and p ~= s) and 1 or 0, p ~= x and 1 or 0, p
  while true do
    local empty = not self:used(i)
    rem, self.rem[i], cont, self.cont[i], self.shf[i] = self.rem[i], rem, self.cont[i], cont, shf
    shf = 1
    if empty then break end
    i = nxt(i)
  end
  if had and p == s then self.cont[nxt(s)] = 1 end
  self.count = self.count + 1
  return true
end

function Filter:fingerprints()
  local out = {}
  for x = 0, n - 1 do
    if self.occ[x] == 1 then
      local p = self:run_start(x)
      repeat
        out[#out + 1] = { x, self.rem[p] }
        p = nxt(p)
      until self.cont[p] == 0
    end
  end
  return out
end

local filters, out = { A = Filter.new(), B = Filter.new() }, {}
for _ = 1, ops do
  local op, f, arg = io.read("l"):match("(%a+) (%a)%s?(%w*)")
  local flt = filters[f]
  if op == "insert" then
    out[#out + 1] = flt:insert(fingerprint(tonumber(arg))) and "ok" or "dup"
  elseif op == "lookup" then
    out[#out + 1] = flt:lookup(fingerprint(tonumber(arg))) and "yes" or "no"
  elseif op == "merge" then
    local added = 0
    for _, fp in ipairs(filters[arg]:fingerprints()) do
      if flt:insert(fp[1], fp[2]) then added = added + 1 end
    end
    out[#out + 1] = added
  elseif op == "count" then
    out[#out + 1] = flt.count
  else
    local cells = {}
    for i = 0, n - 1 do
      cells[i + 1] = flt:used(i) and string.format("%d%d%d:%d", flt.occ[i], flt.cont[i], flt.shf[i], flt.rem[i]) or "."
    end
    out[#out + 1] = f .. ": " .. table.concat(cells, " ")
  end
end
io.write(table.concat(out, "\n"), "\n")
