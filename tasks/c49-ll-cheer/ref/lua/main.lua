local liftlog = require("liftlog")

local function kg(grams)
  return string.format("%d.%03d", grams // 1000, grams % 1000)
end

-- Splits a list into consecutive runs of at most n.
local function chunks(xs, n)
  local out = {}
  for i = 1, #xs, n do
    local run = {}
    for j = i, math.min(i + n - 1, #xs) do run[#run + 1] = xs[j] end
    out[#out + 1] = run
  end
  return out
end

-- Every item of a paged list; fetch takes a cursor and returns a page, or
-- nil and the error, which read_all passes on.
local function read_all(fetch)
  local items, cursor = {}, ""
  repeat
    local page, err = fetch(cursor)
    if not page then return nil, err end
    for _, x in ipairs(page[1]) do items[#items + 1] = x end
    cursor = page[2]
  until cursor == ""
  return items
end

local function cheer(client, token, me, cheered, name, day, out)
  local club, err = client:@@ll_club_find(«token, name»)
  if not club then
    if not (err:find("^not_found:") or err:find("^invalid:")) then error(err) end
    out[#out + 1] = name .. ": no such club"
    return
  end
  local members = assert(read_all(function(cursor) return client:@@ll_club_members(«token, club.id, cursor, 50») end))
  local others = {}
  for _, m in ipairs(members) do
    if m.athlete ~= me then others[#others + 1] = m.athlete end
  end
  if #others == #members then
    out[#out + 1] = name .. ": not a member"
    return
  end
  local handles = {}
  for _, ids in ipairs(chunks(others, 50)) do
    for _, a in ipairs(assert(client:@@ll_athletes_get_many(«token, ids»))) do handles[a.id] = a.handle end
  end
  local todo, wanted, seen = {}, {}, {}
  for _, athlete in ipairs(others) do
    local records, e = read_all(function(cursor) return client:@@ll_records_since(«token, athlete, day, cursor, 50») end)
    local fresh = false
    if records then
      fresh = {}
      for _, r in ipairs(records) do
        if not cheered[r.id] then
          fresh[#fresh + 1] = r
          if not seen[r.exercise] then
            seen[r.exercise] = true
            wanted[#wanted + 1] = r.exercise
          end
        end
      end
    elseif not e:find("^denied:") then
      error(e)
    end
    todo[#todo + 1] = { athlete = athlete, records = fresh }
  end
  table.sort(wanted)
  local names = {}
  for _, ids in ipairs(chunks(wanted, 50)) do
    for _, x in ipairs(assert(client:@@ll_exercises_get_many(«token, ids»))) do names[x.id] = x.name end
  end
  local posted = 0
  for _, t in ipairs(todo) do
    if not t.records then
      out[#out + 1] = handles[t.athlete] .. " private"
    else
      for _, r in ipairs(t.records) do
        local exercise = names[r.exercise]
        local text = string.format("Nice %s: %s kg x %d", exercise, kg(r.grams), r.reps)
        assert(client:@@ll_comment_post(«token, "record", r.id, text»))
        cheered[r.id] = true
        posted = posted + 1
        out[#out + 1] = string.format("%s %s %s x %d", handles[t.athlete], exercise, kg(r.grams), r.reps)
      end
    end
  end
  out[#out + 1] = name .. ": " .. posted .. " new"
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
  local me = assert(client:@@ll_whoami(«token»))
  local mine = assert(read_all(function(cursor) return client:@@ll_comments_by(«token, me, cursor, 50») end))
  local cheered = {}
  for _, k in ipairs(mine) do
    if k.kind == "record" then cheered[k.target] = true end
  end
  for i = 2, #lines do
    local name, day = lines[i]:match("^cheer%s+(%S+)%s+(%d+)%s*$")
    if name then cheer(client, token, me, cheered, name, tonumber(day), out) end
  end
end
io.write(table.concat(out, "\n"), "\n")
