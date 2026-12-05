local cronicle = require("cronicle")

local function kind(err) return err:match("^([%w_]+):") end

local function answer(client, res, text, length)
  local date, err = client:@@cr_parse_date(«text»)
  if not date then
    if kind(err) ~= "invalid" then error(err) end
    return "bad date"
  end
  local windows
  windows, err = client:@@cr_free_windows(«res, date»)
  if not windows then
    local k = kind(err)
    if k == "not_found" or k == "invalid" then return "no such resource" end
    if k ~= "blocked" then error(err) end
    local name, herr = client:@@cr_holiday(«date»)
    if name then return "closed: " .. name end
    if kind(herr) ~= "not_found" then error(herr) end
    return "closed: rest"
  end
  local spans = {}
  for _, w in ipairs(windows) do
    if w[2] - w[1] >= length then
      local base = w[1] - w[1] % 1000
      local a = assert(client:@@cr_format_time(«w[1] - base»))
      local b = assert(client:@@cr_format_time(«w[2] - base»))
      spans[#spans + 1] = a .. "-" .. b
    end
  end
  if #spans > 0 then return "free: " .. table.concat(spans, " ") end
  local start = assert(client:@@cr_stamp(«assert(client:@@cr_add_days(«date, 1»)), 0»))
  local found
  found, err = client:@@cr_first_fit(«res, start, length»)
  if not found then
    if kind(err) ~= "not_found" then error(err) end
    return "full; next: none"
  end
  return "full; next: " .. assert(client:@@cr_format_stamp(«found»))
end

local client = cronicle.connect()
local out = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f == 3 then out[#out + 1] = answer(client, f[1], f[2], math.tointeger(tonumber(f[3]))) .. "\n" end
end
io.write(table.concat(out))
