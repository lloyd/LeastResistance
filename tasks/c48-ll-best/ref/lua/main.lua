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

local function best(client, token, handle, first, last, out)
  local head = string.format("%s %d-%d:", handle, first, last)
  local athlete, err = client:@@ll_athlete_find(«token, handle»)
  if not athlete then
    if not (err:find("^not_found:") or err:find("^invalid:")) then error(err) end
    out[#out + 1] = head .. " unknown"
    return
  end
  local workouts, cursor = {}, ""
  repeat
    local page, e = client:@@ll_workouts_list(«token, athlete.id, first, last, cursor, 50»)
    if not page then
      if e:find("^invalid:") then
        out[#out + 1] = head .. " bad range"
        return
      elseif e:find("^denied:") then
        out[#out + 1] = head .. " private"
        return
      end
      error(e)
    end
    for _, w in ipairs(page[1]) do workouts[#workouts + 1] = w end
    cursor = page[2]
  until cursor == ""
  local busy = {}
  for _, w in ipairs(workouts) do
    if w.sets > 0 then busy[#busy + 1] = w.id end
  end
  local sets = {}
  for _, ids in ipairs(chunks(busy, 20)) do
    for _, s in ipairs(assert(client:@@ll_sets_for_workouts(«token, ids»))) do sets[#sets + 1] = s end
  end
  local top, exercise_ids, volume = {}, {}, 0
  for _, s in ipairs(sets) do
    local t = top[s.exercise]
    if not t then
      t = { grams = -1, reps = 0, n = 0 }
      top[s.exercise] = t
      exercise_ids[#exercise_ids + 1] = s.exercise
    end
    if s.grams > t.grams or (s.grams == t.grams and s.reps > t.reps) then
      t.grams, t.reps = s.grams, s.reps
    end
    t.n = t.n + 1
    volume = volume + s.grams * s.reps
  end
  table.sort(exercise_ids)
  local names = {}
  for _, ids in ipairs(chunks(exercise_ids, 50)) do
    for _, e in ipairs(assert(client:@@ll_exercises_get_many(«token, ids»))) do names[e.id] = e.name end
  end
  table.sort(exercise_ids, function(a, b) return names[a] < names[b] end)
  out[#out + 1] = string.format("%s %d workouts, %d sets, %s kg", head, #workouts, #sets, kg(volume))
  for _, e in ipairs(exercise_ids) do
    local t = top[e]
    out[#out + 1] = string.format("- %s %s x %d, %d sets", names[e], kg(t.grams), t.reps, t.n)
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
    local who, first, last = lines[i]:match("^best%s+(%S+)%s+(%d+)%s+(%d+)%s*$")
    if who then best(client, token, who, tonumber(first), tonumber(last), out) end
  end
end
io.write(table.concat(out, "\n"), "\n")
