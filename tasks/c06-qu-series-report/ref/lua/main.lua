local quant = require("quant")

local client = quant.connect()

-- Raises the library's failure message so report can stop at the first one.
local function must(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function fmt(q) return q.amount .. " " .. q.unit end

local function report(name, unit, mode)
  local readings = {}
  while true do
    local page = must(client:@@qu_readings(«name, #readings, 100»))
    for _, r in ipairs(page) do readings[#readings + 1] = r end
    if #page < 100 then break end
  end
  if #readings == 0 then return name .. ": n=0" end
  local total = must(client:@@qu_convert(«readings[1], unit, mode»))
  local lo, hi = readings[1], readings[1]
  for i = 2, #readings do
    local r = readings[i]
    local v = must(client:@@qu_convert(«r, unit, mode»))
    total = must(client:@@qu_add(«total, v»))
    if must(client:@@qu_compare(«r, lo»)) < 0 then
      lo = r
    elseif must(client:@@qu_compare(«r, hi»)) > 0 then
      hi = r
    end
  end
  return string.format("%s: n=%d sum=%s min=%s max=%s", name, #readings, fmt(total), fmt(lo), fmt(hi))
end

local out = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local name, unit, mode = line:match("^(%S+) (%S+) (%S+)$")
  local ok, res = pcall(report, name, unit, mode)
  if ok then
    out[#out + 1] = res
  elseif type(res) == "string" and res:find("^[a-z_]+:") then
    out[#out + 1] = name .. ": " .. res:match("^([a-z_]+):")
  else
    error(res, 0)
  end
end
io.write(table.concat(out, "\n"), #out > 0 and "\n" or "")
