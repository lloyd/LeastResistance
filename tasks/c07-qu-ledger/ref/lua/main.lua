local quant = require("quant")

local client = quant.connect()

-- Raises the library's failure message so a command stops at its first failure.
local function must(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function fmt(q) return q.amount .. " " .. q.unit end

local function total(unit)
  local acc, n, after = must(client:@@qu_make(«0, unit»)), 0, ""
  while true do
    local page = must(client:@@qu_registers(«"", after, 100»))
    for _, reg in ipairs(page) do
      local v, err = client:@@qu_convert(«must(client:@@qu_load(«reg»)), unit, "nearest"»)
      if v then
        acc = must(client:@@qu_add(«acc, v»))
        n = n + 1
      elseif not err:find("^mismatch:") then
        error(err, 0)
      end
    end
    if #page < 100 then break end
    after = page[#page]
  end
  return "total " .. fmt(acc) .. " over " .. n .. " registers"
end

local function run(f)
  local cmd, a = f[1], f[2]
  if cmd == "set" or cmd == "add" or cmd == "sub" then
    local q = must(client:@@qu_parse(«f[3] .. " " .. f[4]»))
    if cmd == "set" then
      must(client:@@qu_store(«a, q»))
      return a .. " = " .. fmt(q)
    elseif cmd == "sub" then
      return a .. " = " .. fmt(must(client:@@qu_withdraw(«a, q»)))
    end
    local r, err = client:@@qu_deposit(«a, q»)
    if r then return a .. " = " .. fmt(r) end
    if not err:find("^not_found:") then error(err, 0) end
    must(client:@@qu_store(«a, q»))
    return a .. " = " .. fmt(q)
  elseif cmd == "in" then
    return a .. " = " .. fmt(must(client:@@qu_rebase(«a, f[3], f[4]»)))
  elseif cmd == "scale" then
    local cur = must(client:@@qu_load(«a»))
    local num, den = math.tointeger(tonumber(f[3])), math.tointeger(tonumber(f[4]))
    local q = must(client:@@qu_scale(«cur, num, den, f[5]»))
    must(client:@@qu_store(«a, q»))
    return a .. " = " .. fmt(q)
  elseif cmd == "drop" then
    must(client:@@qu_clear(«a»))
    return a .. " dropped"
  elseif cmd == "seal" then
    must(client:@@qu_seal(«a»))
    return a .. " sealed"
  elseif cmd == "unseal" then
    must(client:@@qu_unseal(«a»))
    return a .. " unsealed"
  elseif cmd == "unit" then
    must(client:@@qu_define_unit(«a, f[5], math.tointeger(tonumber(f[3])), math.tointeger(tonumber(f[4]))»))
    local fac = must(client:@@qu_factor(«a»))
    local base = must(client:@@qu_base_unit(«must(client:@@qu_dimension_of(«a»))»))
    return a .. " = " .. fac[1] .. "/" .. fac[2] .. " " .. base
  elseif cmd == "dim" then
    must(client:@@qu_define_dimension(«a, f[3]»))
    return a .. " base " .. f[3]
  elseif cmd == "forget" then
    must(client:@@qu_remove_unit(«a»))
    return a .. " forgotten"
  elseif cmd == "total" then
    return total(a)
  end
  local lines = {}
  for _, d in ipairs(must(client:@@qu_dimensions())) do
    local base = must(client:@@qu_base_unit(«d»))
    lines[#lines + 1] = d .. " " .. base .. " " .. #must(client:@@qu_units(«d»))
  end
  return table.concat(lines, "\n")
end

local out = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("[^ ]+") do f[#f + 1] = w end
  local ok, res = pcall(run, f)
  if ok then
    out[#out + 1] = res
  elseif type(res) == "string" and res:find("^[a-z_]+:") then
    out[#out + 1] = res:match("^([a-z_]+):")
  else
    error(res, 0)
  end
end
io.write(table.concat(out, "\n"), #out > 0 and "\n" or "")
