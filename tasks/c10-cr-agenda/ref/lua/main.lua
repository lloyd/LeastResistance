local cronicle = require("cronicle")

local PAGE = 20

local function kind(err) return err:match("^([%w_]+):") end

local function agenda(client, res, a, b, out)
  local first, e1 = client:@@cr_parse_date(«a»)
  if not first then
    if kind(e1) ~= "invalid" then error(e1) end
    out[#out + 1] = "bad date"
    return
  end
  local last, e2 = client:@@cr_parse_date(«b»)
  if not last then
    if kind(e2) ~= "invalid" then error(e2) end
    out[#out + 1] = "bad date"
    return
  end
  local since = assert(client:@@cr_stamp(«first, 0»))
  local till = assert(client:@@cr_stamp(«last, 999»)) + 1
  if till < since then
    out[#out + 1] = "bad range"
    return
  end
  local rows, at = {}, since
  while true do
    local page, err = client:@@cr_bookings(«res, at, till, PAGE»)
    if not page then
      local k = kind(err)
      if k ~= "not_found" and k ~= "invalid" then error(err) end
      out[#out + 1] = "no such resource"
      return
    end
    for _, bk in ipairs(page) do rows[#rows + 1] = bk end
    if #page < PAGE then break end
    at = page[#page].start + 1
  end
  for _, bk in ipairs(rows) do
    local day = assert(client:@@cr_stamp_date(«bk.start»))
    local base = bk.start - bk.start % 1000
    local wd, err = client:@@cr_weekday(«day»)
    local weekday
    if wd then
      weekday = "w" .. wd
    elseif kind(err) == "outside" then
      weekday = "fold"
    else
      error(err)
    end
    local start = assert(client:@@cr_format_time(«bk.start - base»))
    local stop = assert(client:@@cr_format_time(«bk.stop - base»))
    local date = assert(client:@@cr_format_date(«day»))
    out[#out + 1] = string.format("%s %s %s-%s %s #%d", date, weekday, start, stop, bk.who, bk.id)
  end
  out[#out + 1] = "total " .. #rows
end

local client = cronicle.connect()
local out = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f == 3 then agenda(client, f[1], f[2], f[3], out) end
end
io.write(table.concat(out, "\n"), #out > 0 and "\n" or "")
