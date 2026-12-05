local liftlog = require("liftlog")

local RANK = { owner = 0, admin = 1, member = 2 }

local function roster(client, token, name, out)
  local club, err = client:@@ll_club_find(«token, name»)
  if not club then
    if not (err:find("^not_found:") or err:find("^invalid:")) then error(err) end
    out[#out + 1] = name .. ": no such club"
    return
  end
  local rows, cursor = {}, ""
  repeat
    local page = assert(client:@@ll_club_members(«token, club.id, cursor, 50»))
    local members = page[1]
    cursor = page[2]
    local ids = {}
    for i, m in ipairs(members) do ids[i] = m.athlete end
    local handles = {}
    for _, a in ipairs(assert(client:@@ll_athletes_get_many(«token, ids»))) do handles[a.id] = a.handle end
    for _, m in ipairs(members) do
      rows[#rows + 1] = { rank = RANK[m.role], handle = handles[m.athlete], role = m.role, since = m.since }
    end
  until cursor == ""
  table.sort(rows, function(a, b)
    if a.rank ~= b.rank then return a.rank < b.rank end
    return a.handle < b.handle
  end)
  out[#out + 1] = name .. ": " .. #rows
  for _, r in ipairs(rows) do out[#out + 1] = r.role .. " " .. r.handle .. " " .. r.since end
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
local handle, password = lines[1]:match("^login%s+(%S+)%s+(%S+)")
local client = liftlog.connect()
local token, err = client:@@ll_login(«handle, password»)
local out = {}
if not token then
  if not err:find("^denied:") then error(err) end
  out[1] = "login denied"
else
  for i = 2, #lines do
    local name = lines[i]:match("^club%s+(%S+)%s*$")
    if name then roster(client, token, name, out) end
  end
end
io.write(table.concat(out, "\n"), "\n")
