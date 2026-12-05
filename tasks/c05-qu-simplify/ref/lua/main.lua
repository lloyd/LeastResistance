local quant = require("quant")

local client = quant.connect()
local dim_of, factor, ranked = {}, {}, {}
local out = {}

local function bigger_first(a, b)
  local x, y = factor[a][1] * factor[b][2], factor[b][1] * factor[a][2]
  if x ~= y then return x > y end
  return a < b
end

local input = io.read("a")
for line in input:gmatch("([^\n]*)\n") do
  local q, err = client:@@qu_parse(«line»)
  if not q then
    if err:find("^invalid:") then
      out[#out + 1] = "invalid"
    elseif err:find("^not_found:") then
      out[#out + 1] = "unknown"
    else
      error(err)
    end
  else
    if not dim_of[q.unit] then dim_of[q.unit] = assert(client:@@qu_dimension_of(«q.unit»)) end
    local d = dim_of[q.unit]
    if not ranked[d] then
      local names = assert(client:@@qu_units(«d»))
      for _, n in ipairs(names) do
        if not factor[n] then factor[n] = assert(client:@@qu_factor(«n»)) end
      end
      table.sort(names, bigger_first)
      ranked[d] = names
    end
    for _, cand in ipairs(ranked[d]) do
      local r, e = client:@@qu_convert(«q, cand, "exact"»)
      if r then
        out[#out + 1] = r.amount .. " " .. r.unit
        break
      elseif not e:find("^inexact:") then
        error(e)
      end
    end
  end
end
io.write(table.concat(out, "\n"), #out > 0 and "\n" or "")
