local kvtape = require("kvtape")

local client = kvtape.connect()
local out = {}

local function emit(s) out[#out + 1] = s .. "\n" end

local function kind(err) return err:match("^([%w_]+):") end

-- Runs a group; every step returns true, or nil and the failing kind.
local function run_group(ops)
  local marks, order, written = {}, {}, 0

  local function mark(...)
    for _, t in ipairs({ ... }) do
      if marks[t] == nil then
        local m, err = client:@@mark(«t»)
        if not m then return nil, kind(err) end
        marks[t] = m
        order[#order + 1] = t
      end
    end
    return true
  end

  local function call(v, err)
    if v == nil then error({ kind(err) }, 0) end
    return v
  end

  local function apply(f)
    local op = f[1]
    if op == "set" or op == "del" or op == "add" then
      local ok, k = mark(f[2])
      if not ok then return nil, k end
      if op == "set" then
        call(client:@@put(«f[2], f[3], tonumber(f[4])»))
      elseif op == "del" then
        call(client:@@remove(«f[2], f[3]»))
      else
        local value = call(client:@@get(«f[2], f[3]»)) + tonumber(f[4])
        call(client:@@put(«f[2], f[3], value»))
      end
      written = written + 1
    elseif op == "move" then
      local src, dst, key = f[2], f[3], f[4]
      local ok, k = mark(src, dst)
      if not ok then return nil, k end
      local value = call(client:@@get(«src, key»))
      call(client:@@put(«dst, key, value»))
      written = written + 1
      call(client:@@remove(«src, key»))
      written = written + 1
    elseif op == "expect" then
      if call(client:@@get(«f[2], f[3]»)) ~= tonumber(f[4]) then return nil, "mismatch" end
    elseif op == "abort" then
      return nil, "aborted"
    end
    return true
  end

  for n, f in ipairs(ops) do
    local ok, a, b = pcall(apply, f)
    local failed
    if not ok then
      if type(a) ~= "table" then error(a, 0) end
      failed = a[1]
    elseif not a then
      failed = b
    end
    if failed then
      for _, t in ipairs(order) do assert(client:@@rewind(«t, marks[t]»)) end
      return string.format("failed %d %s undone %d", n, failed, written)
    end
  end
  return "ok " .. written
end

local function top(cmd, tape)
  local v, err
  if cmd == "check" then
    local records
    records, err = client:@@records(«tape»)
    if records then
      local live = assert(client:@@size(«tape»))
      return string.format("%s records %d live %d", tape, records, live)
    end
  else
    v, err = client:@@compact(«tape»)
    if v then return string.format("%s dropped %d", tape, v) end
  end
  if kind(err) == "not_found" then return tape .. " missing" end
  if kind(err) == "invalid" then return tape .. " invalid" end
  error(err)
end

local label, ops = nil, {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f > 0 then
    if label then
      if f[1] == "end" then
        emit(label .. " " .. run_group(ops))
        label = nil
      else
        ops[#ops + 1] = f
      end
    elseif f[1] == "begin" then
      label, ops = f[2], {}
    else
      emit(top(f[1], f[2]))
    end
  end
end
io.write(table.concat(out))
