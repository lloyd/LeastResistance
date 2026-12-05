local liftlog = require("liftlog")

local MAX_DAY = 100000

local function kind(err) return err:match("^([%w_]+):") end

-- Reads every page of a list; fetch(cursor) returns a page, or nil and an error.
local function pages(fetch)
  local items, cursor = {}, ""
  repeat
    local page, err = fetch(cursor)
    if not page then return nil, err end
    for _, x in ipairs(page[1]) do items[#items + 1] = x end
    cursor = page[2]
  until cursor == ""
  return items
end

local function shift(client, token, me, first, last, n, out)
  local head = string.format("shift %d %d %d", first, last, n)
  local todo, err = pages(function(cursor) return client:@@ll_workouts_list(«token, me, first, last, cursor, 50») end)
  if not todo then
    if kind(err) ~= "invalid" then error(err) end
    out[#out + 1] = head .. ": bad range"
    return
  end
  -- Where each workout that could clash is now: those being moved and those
  -- already on a day they could move to.
  local at = {}
  for _, w in ipairs(todo) do at[w.id] = { day = w.day, title = w.title } end
  local lo, hi = math.max(0, first + n), math.min(MAX_DAY, last + n)
  if lo <= hi then
    local near = assert(pages(function(cursor) return client:@@ll_workouts_list(«token, me, lo, hi, cursor, 50») end))
    for _, w in ipairs(near) do at[w.id] = { day = w.day, title = w.title } end
  end
  table.sort(todo, function(a, b)
    if n > 0 then a, b = b, a end
    if a.day ~= b.day then return a.day < b.day end
    return a.id < b.id
  end)
  local moved = 0
  for _, w in ipairs(todo) do
    local to = w.day + n
    if to < 0 or to > MAX_DAY then
      out[#out + 1] = string.format("kept %d: bad day", w.id)
    else
      local clash
      for k, x in pairs(at) do
        if k ~= w.id and x.day == to and x.title == w.title and (not clash or k < clash) then clash = k end
      end
      if clash then
        out[#out + 1] = string.format("kept %d: clash with %d", w.id, clash)
      else
        assert(client:@@ll_workout_move(«token, w.id, to»))
        at[w.id].day = to
        moved = moved + 1
        out[#out + 1] = string.format("moved %d %d to %d", w.id, w.day, to)
      end
    end
  end
  out[#out + 1] = string.format("%s: %d moved, %d kept", head, moved, #todo - moved)
end

local function set_tags(client, token, me, key, tags, out)
  local w, err = client:@@ll_workout_find(«token, me, key»)
  if not w then
    if kind(err) ~= "not_found" and kind(err) ~= "invalid" then error(err) end
    out[#out + 1] = key .. ": no such workout"
    return
  end
  local want, wanted = {}, {}
  for _, t in ipairs(tags) do
    if not want[t] then
      want[t] = true
      wanted[#wanted + 1] = t
    end
  end
  if #wanted > 8 then
    out[#out + 1] = key .. ": too many tags"
    return
  end
  local have = {}
  local current = assert(client:@@ll_workout_tags(«token, w.id»))
  for _, t in ipairs(current) do have[t] = true end
  table.sort(wanted)
  local changes = {}
  -- Removing first keeps the workout under its limit of 8 tags.
  for _, t in ipairs(current) do
    if not want[t] then
      assert(client:@@ll_workout_untag(«token, w.id, t»))
      changes[#changes + 1] = "-" .. t
    end
  end
  for _, t in ipairs(wanted) do
    if not have[t] then
      assert(client:@@ll_workout_tag(«token, w.id, t»))
      changes[#changes + 1] = "+" .. t
    end
  end
  out[#out + 1] = key .. ": " .. (#changes > 0 and table.concat(changes, " ") or "unchanged")
end

local function retag(client, token, me, old, new, out)
  -- Read them all first: untagging shrinks the list under its cursors.
  local tagged = assert(pages(function(cursor) return client:@@ll_workouts_tagged(«token, me, old, cursor, 50») end))
  for _, w in ipairs(tagged) do
    assert(client:@@ll_workout_untag(«token, w.id, old»))
    local ok, err = client:@@ll_workout_tag(«token, w.id, new»)
    if not ok and kind(err) ~= "conflict" then error(err) end
  end
  out[#out + 1] = string.format("retag %s %s: %d workouts", old, new, #tagged)
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
local handle, password = lines[1]:match("^login%s+(%S+)%s+(%S+)")
local client = liftlog.connect()
local token, err = client:@@ll_login(«handle, password»)
local out = {}
if not token then
  if kind(err) ~= "denied" then error(err) end
  out[1] = "login denied"
else
  local me = assert(client:@@ll_whoami(«token»))
  for i = 2, #lines do
    local f = {}
    for w in lines[i]:gmatch("%S+") do f[#f + 1] = w end
    if f[1] == "shift" then
      shift(client, token, me, tonumber(f[2]), tonumber(f[3]), tonumber(f[4]), out)
    elseif f[1] == "tags" then
      set_tags(client, token, me, f[2], { table.unpack(f, 3) }, out)
    elseif f[1] == "retag" then
      retag(client, token, me, f[2], f[3], out)
    end
  end
end
io.write(table.concat(out, "\n"), "\n")
