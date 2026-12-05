local quant = require("quant")

local ATTEMPTS = 3
local client = quant.connect()

local function kind(err) return err:match("^([a-z_]+):") end

-- Archives one register; returns the line to print.
local function archive(series, unit, reg)
  local q, err = client:@@qu_load(«reg»)
  if not q then return reg .. ": " .. kind(err) end
  local v
  v, err = client:@@qu_convert(«q, unit, "nearest"»)
  if not v then return reg .. ": " .. kind(err) end
  local index
  index, err = client:@@qu_record(«series, v»)
  if not index then return reg .. ": " .. kind(err) end
  for attempt = 1, ATTEMPTS do
    local ok
    ok, err = client:@@qu_clear(«reg»)
    if ok then return string.format("%s: archived as %s[%d] = %d %s", reg, series, index, v.amount, v.unit) end
    if kind(err) ~= "busy" or attempt == ATTEMPTS then break end
  end
  assert(client:@@qu_truncate(«series, index»))
  return reg .. ": " .. kind(err)
end

local function matching(prefix)
  local names, after = {}, ""
  while true do
    local page = assert(client:@@qu_registers(«prefix, after, 100»))
    for _, n in ipairs(page) do names[#names + 1] = n end
    if #page < 100 then return names end
    after = page[#page]
  end
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]*") do lines[#lines + 1] = line end
local series, unit = lines[1]:match("^archive (%S+) (%S+)$")
local ok, err = client:@@qu_dimension_of(«unit»)
if not ok then
  io.write(unit, ": ", kind(err), "\n")
  return
end
local out = {}
for i = 2, #lines do
  local line = lines[i]
  if line ~= "" then
    local names = { line }
    if line:sub(-1) == "*" then
      names = matching(line:sub(1, -2))
      if #names == 0 then out[#out + 1] = line .. ": none" end
    end
    for _, reg in ipairs(names) do out[#out + 1] = archive(series, unit, reg) end
  end
end
local n, lerr = client:@@qu_series_length(«series»)
if not n then
  if kind(lerr) ~= "not_found" then error(lerr) end
  n = 0
end
out[#out + 1] = series .. ": " .. n .. " readings"
io.write(table.concat(out, "\n"), "\n")
