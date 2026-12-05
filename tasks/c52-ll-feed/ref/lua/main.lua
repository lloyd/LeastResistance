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

local function digest(client, token, day, out)
  local workouts, cursor = {}, ""
  while true do
    local page = assert(client:@@ll_feed(«token, cursor, 50»))
    local items = page[1]
    for _, w in ipairs(items) do
      if w.day >= day then workouts[#workouts + 1] = w end
    end
    cursor = page[2]
    -- The feed runs latest first, so nothing after this page is recent enough.
    if cursor == "" or items[#items].day < day then break end
  end
  local busy, owner, stats, athletes = {}, {}, {}, {}
  for _, w in ipairs(workouts) do
    if w.sets > 0 then busy[#busy + 1] = w.id end
    owner[w.id] = w.athlete
    if not stats[w.athlete] then
      stats[w.athlete] = { workouts = 0, sets = 0, volume = 0 }
      athletes[#athletes + 1] = w.athlete
    end
    stats[w.athlete].workouts = stats[w.athlete].workouts + 1
  end
  local exercise_ids, seen = {}, {}
  for _, ids in ipairs(chunks(busy, 20)) do
    for _, s in ipairs(assert(client:@@ll_sets_for_workouts(«token, ids»))) do
      local st = stats[owner[s.workout]]
      st.sets = st.sets + 1
      st.volume = st.volume + s.grams * s.reps
      local t = st.top
      if not t or s.grams > t.grams
        or (s.grams == t.grams and (s.reps > t.reps or (s.reps == t.reps and s.id < t.id))) then
        st.top = s
      end
      if not seen[s.exercise] then
        seen[s.exercise] = true
        exercise_ids[#exercise_ids + 1] = s.exercise
      end
    end
  end
  table.sort(athletes)
  table.sort(exercise_ids)
  local handles, names = {}, {}
  for _, ids in ipairs(chunks(athletes, 50)) do
    for _, a in ipairs(assert(client:@@ll_athletes_get_many(«token, ids»))) do handles[a.id] = a.handle end
  end
  for _, ids in ipairs(chunks(exercise_ids, 50)) do
    for _, e in ipairs(assert(client:@@ll_exercises_get_many(«token, ids»))) do names[e.id] = e.name end
  end
  table.sort(athletes, function(a, b)
    if stats[a].volume ~= stats[b].volume then return stats[a].volume > stats[b].volume end
    return handles[a] < handles[b]
  end)
  out[#out + 1] = string.format("digest %d: %d workouts from %d athletes", day, #workouts, #athletes)
  for _, a in ipairs(athletes) do
    local st = stats[a]
    local line = string.format("%s %d workouts, %d sets, %s kg", handles[a], st.workouts, st.sets, kg(st.volume))
    if st.top then
      line = line .. string.format(", best %s %s x %d", names[st.top.exercise], kg(st.top.grams), st.top.reps)
    end
    out[#out + 1] = line
  end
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
    local day = lines[i]:match("^digest%s+(%d+)%s*$")
    if day then digest(client, token, tonumber(day), out) end
  end
end
io.write(table.concat(out, "\n"), "\n")
