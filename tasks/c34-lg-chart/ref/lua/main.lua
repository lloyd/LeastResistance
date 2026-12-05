local ledger = require("ledger")

local TYPES = { "asset", "liability", "equity", "income", "expense" }

local function money(v, scale)
  if scale == 0 then return string.format("%d", v) end
  local unit = 1
  for _ = 1, scale do unit = unit * 10 end
  local a = math.abs(v)
  return string.format("%s%d.%0" .. scale .. "d", v < 0 and "-" or "", a // unit, a % unit)
end

local client = ledger.connect()
local scales, out = {}, {}
local function emit(s) out[#out + 1] = s .. "\n" end

-- Raised failures carry the library's message so a query can report its kind.
local function check(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function children(parent)
  local names, after = {}, ""
  while true do
    local page = check(client:@@lg_children(«parent, after, 100»))
    for _, n in ipairs(page) do names[#names + 1] = n end
    if #page < 100 then return names end
    after = page[#page]
  end
end

local function show(name, depth, code, as_of)
  local total = check(client:@@lg_rollup(«name, as_of»))
  local closed = client:@@lg_account_closed(«name»)
  local mark = closed and " closed" or ""
  emit(string.rep("  ", depth) .. name .. " " .. money(total, scales[code]) .. " " .. code .. mark)
  for _, child in ipairs(children(name)) do show(child, depth + 1, code, as_of) end
  return total
end

local function tree(name, as_of)
  local code = check(client:@@lg_account_currency(«name»))
  if not scales[code] then scales[code] = check(client:@@lg_currency_scale(«code»)) end
  return code, show(name, 0, code, as_of)
end

local last = check(client:@@lg_last_seq())
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  local as_of
  if f[1] == "last" then
    as_of = last
  elseif f[1]:find("^%-?%d+$") and math.tointeger(tonumber(f[1])) >= 0 and math.tointeger(tonumber(f[1])) <= last then
    as_of = math.tointeger(tonumber(f[1]))
  end
  if not as_of then
    emit("as of " .. f[1] .. ": invalid")
  else
    emit("as of " .. as_of)
    if f[2] then
      local ok, err = pcall(tree, f[2], as_of)
      if not ok then
        if err:find("^invalid:") then
          emit(f[2] .. ": invalid")
        elseif err:find("^not_found:") then
          emit(f[2] .. ": not found")
        else
          error(err, 0)
        end
      end
    else
      local totals = {}
      for _, name in ipairs(children("")) do
        local kind = check(client:@@lg_account_type(«name»))
        local code, total = tree(name, as_of)
        totals[kind] = totals[kind] or {}
        totals[kind][code] = (totals[kind][code] or 0) + total
      end
      for _, kind in ipairs(TYPES) do
        local codes = {}
        for code in pairs(totals[kind] or {}) do codes[#codes + 1] = code end
        table.sort(codes)
        for _, code in ipairs(codes) do
          emit("total " .. kind .. " " .. code .. " " .. money(totals[kind][code], scales[code]))
        end
      end
    end
  end
end
io.write(table.concat(out))
