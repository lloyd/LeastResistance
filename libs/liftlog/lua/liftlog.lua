-- liftlog: a workout-logging site. See liftlog.md.
local M = {}

local FIXTURE = "liftlog_fixture.txt"
local STATE = "liftlog_state.txt"
local MAX_DAY = 100000
local MAX_GRAMS = 1000000
local MAX_REPS = 1000
local MAX_WAIT = 10000
local PAGE_MAX = 50
local BATCH_MAX = 50
local SET_BATCH_MAX = 20
local SETS_MAX = 50
local TAGS_MAX = 8
local TEXT_MAX = 140

local function fail(kind, msg) error({ kind, msg }, 0) end

local function is_int(v) return math.type(v) == "integer" end

local function slug(s)
  if type(s) ~= "string" or #s < 1 or #s > 24 or not s:find("^[a-z0-9_]+$") then
    fail("invalid", "bad name " .. tostring(s))
  end
end

local function word(s)
  if type(s) ~= "string" or #s < 1 or #s > 32 or not s:find("^[A-Za-z0-9_.:%-]+$") then
    fail("invalid", "bad word " .. tostring(s))
  end
end

local function check_text(s)
  if type(s) ~= "string" or #s < 1 or #s > TEXT_MAX or not s:find("^[ -~]+$")
      or s:sub(1, 1) == " " or s:sub(-1) == " " then
    fail("invalid", "bad text")
  end
end

local function range(v, lo, hi, what)
  if not is_int(v) or v < lo or v > hi then fail("invalid", "bad " .. what .. " " .. tostring(v)) end
end

local function check_day(d) range(d, 0, MAX_DAY, "day") end

local function check_load(grams, reps)
  range(grams, 0, MAX_GRAMS, "grams")
  range(reps, 1, MAX_REPS, "reps")
end

local function check_kind(kind)
  if kind ~= "workout" and kind ~= "record" and kind ~= "club" then fail("invalid", "bad kind " .. tostring(kind)) end
end

-- The offset a cursor stands for, after checking it and the page size.
local function cursor_offset(cursor, limit)
  range(limit, 1, PAGE_MAX, "limit")
  if cursor == "" then return 0 end
  if type(cursor) ~= "string" or #cursor > 10 or not cursor:find("^c[1-9][0-9]*$") then
    fail("invalid", "bad cursor " .. tostring(cursor))
  end
  return math.tointeger(tonumber(cursor:sub(2)))
end

local function slice(items, off, limit)
  local out = {}
  for i = off + 1, math.min(off + limit, #items) do out[#out + 1] = items[i] end
  local stop = off + limit
  return { out, stop < #items and ("c" .. stop) or "" }
end

local function id_list(ids, cap)
  if type(ids) ~= "table" or #ids < 1 or #ids > cap then fail("invalid", "bad id list") end
  local seen, out = {}, {}
  for _, v in ipairs(ids) do
    if not is_int(v) then fail("invalid", "bad id list") end
    if not seen[v] then
      seen[v] = true
      out[#out + 1] = v
    end
  end
  table.sort(out)
  return out
end

local function by_id(a, b) return a.id < b.id end

local function values(t)
  local out = {}
  for _, v in pairs(t) do out[#out + 1] = v end
  return out
end

local function sorted_rows(t)
  local out = values(t)
  table.sort(out, by_id)
  return out
end

local function filter(list, pred)
  local out = {}
  for _, v in ipairs(list) do
    if pred(v) then out[#out + 1] = v end
  end
  return out
end

local function map(list, fn)
  local out = {}
  for i, v in ipairs(list) do out[i] = fn(v) end
  return out
end

local function pair_less(a, b)
  if a[1] ~= b[1] then return a[1] < b[1] end
  return a[2] < b[2]
end

local function find_pair(list, a, b)
  for i, p in ipairs(list) do
    if p[1] == a and p[2] == b then return i end
  end
  return nil
end

local function parse(text)
  local db = {
    athletes = {}, exercises = {}, workouts = {}, sets = {}, records = {}, clubs = {}, comments = {}, uploads = {},
    tags = {}, members = {}, invites = {}, follows = {}, today = 0, limit = nil, ttl = 0, faults = {}, ids = 0,
  }
  for line in (text .. "\n"):gmatch("([^\n]*)\n") do
    local f = {}
    for w in (line .. " "):gmatch("([^ ]*) ") do f[#f + 1] = w end
    local op, n = f[1], {}
    for i = 2, #f do
      n[i - 1] = f[i]:find("^%-?[0-9]+$") and math.tointeger(tonumber(f[i])) or 0
    end
    if op == "athlete" and #f >= 6 then
      db.athletes[n[1]] = { id = n[1], handle = f[3], password = f[4], name = f[5], hidden = n[5] ~= 0 }
    elseif op == "exercise" and #f >= 4 then
      db.exercises[n[1]] = { id = n[1], name = f[3], group = f[4] }
    elseif op == "workout" and #f >= 6 then
      db.workouts[n[1]] = { id = n[1], athlete = n[2], day = n[3], title = f[5], key = f[6] == "-" and "" or f[6] }
    elseif op == "set" and #f >= 6 then
      db.sets[n[1]] = { id = n[1], workout = n[2], exercise = n[3], grams = n[4], reps = n[5] }
    elseif op == "tag" and #f >= 3 then
      if not find_pair(db.tags, n[1], f[3]) then db.tags[#db.tags + 1] = { n[1], f[3] } end
    elseif op == "record" and #f >= 8 then
      db.records[n[1]] = { id = n[1], athlete = n[2], exercise = n[3], grams = n[4], reps = n[5], day = n[6], workout = n[7] }
    elseif op == "club" and #f >= 5 then
      db.clubs[n[1]] = { id = n[1], name = f[3], owner = n[3], open = n[4] ~= 0 }
    elseif op == "member" and #f >= 5 then
      db.members = filter(db.members, function(m) return not (m.club == n[1] and m.athlete == n[2]) end)
      db.members[#db.members + 1] = { club = n[1], athlete = n[2], role = f[4], since = n[4] }
    elseif op == "invite" and #f >= 3 then
      if not find_pair(db.invites, n[1], n[2]) then db.invites[#db.invites + 1] = { n[1], n[2] } end
    elseif op == "follow" and #f >= 3 then
      if not find_pair(db.follows, n[1], n[2]) then db.follows[#db.follows + 1] = { n[1], n[2] } end
    elseif op == "comment" and #f >= 7 then
      db.comments[n[1]] = { id = n[1], author = n[2], kind = f[4], target = n[4], day = n[5],
        text = table.concat(f, " ", 7) }
    elseif op == "upload" and #f >= 8 then
      db.uploads[n[1]] = { id = n[1], athlete = n[2], day = n[3], title = f[5], key = f[6] == "-" and "" or f[6],
        state = f[7], workout = n[7], lines = {} }
    elseif op == "line" and #f >= 5 and db.uploads[n[1]] then
      local lines = db.uploads[n[1]].lines
      lines[#lines + 1] = { n[2], n[3], n[4] }
    elseif op == "today" and #f >= 2 then
      db.today = n[1]
    elseif op == "limit" and #f >= 3 and n[1] > 0 and n[2] > 0 then
      db.limit = { n[1], n[2] }
    elseif op == "ttl" and #f >= 2 then
      db.ttl = n[1]
    elseif op == "fault" and #f >= 4 then
      db.faults[f[2] .. " " .. n[2]] = f[4]
    elseif op == "ids" and #f >= 2 then
      db.ids = n[1]
    end
  end
  return db
end

local Client = {}
Client.__index = Client

function Client:_dump()
  local out = {}
  local function add(...) out[#out + 1] = table.concat({ ... }, " ") .. "\n" end
  for _, a in ipairs(sorted_rows(self.athletes)) do add("athlete", a.id, a.handle, a.password, a.name, a.hidden and 1 or 0) end
  for _, e in ipairs(sorted_rows(self.exercises)) do add("exercise", e.id, e.name, e.group) end
  for _, w in ipairs(sorted_rows(self.workouts)) do
    add("workout", w.id, w.athlete, w.day, w.title, w.key == "" and "-" or w.key)
  end
  for _, s in ipairs(sorted_rows(self.sets)) do add("set", s.id, s.workout, s.exercise, s.grams, s.reps) end
  local tags = map(self.tags, function(x) return x end)
  table.sort(tags, pair_less)
  for _, t in ipairs(tags) do add("tag", t[1], t[2]) end
  for _, r in ipairs(sorted_rows(self.records)) do
    add("record", r.id, r.athlete, r.exercise, r.grams, r.reps, r.day, r.workout)
  end
  for _, c in ipairs(sorted_rows(self.clubs)) do add("club", c.id, c.name, c.owner, c.open and 1 or 0) end
  local members = map(self.members, function(x) return x end)
  table.sort(members, function(a, b)
    if a.club ~= b.club then return a.club < b.club end
    return a.athlete < b.athlete
  end)
  for _, m in ipairs(members) do add("member", m.club, m.athlete, m.role, m.since) end
  local invites = map(self.invites, function(x) return x end)
  table.sort(invites, pair_less)
  for _, p in ipairs(invites) do add("invite", p[1], p[2]) end
  local follows = map(self.follows, function(x) return x end)
  table.sort(follows, pair_less)
  for _, p in ipairs(follows) do add("follow", p[1], p[2]) end
  for _, c in ipairs(sorted_rows(self.comments)) do add("comment", c.id, c.author, c.kind, c.target, c.day, c.text) end
  for _, u in ipairs(sorted_rows(self.uploads)) do
    add("upload", u.id, u.athlete, u.day, u.title, u.key == "" and "-" or u.key, u.state, u.workout)
    for _, l in ipairs(u.lines) do add("line", u.id, l[1], l[2], l[3]) end
  end
  return table.concat(out)
end

function Client:_save_state()
  if self.save then
    local f = assert(io.open(self.save, "w"))
    f:write(self:_dump(), "calls ", self.calls, "\n")
    f:close()
  end
end

-- Runs a call body, saves the site, and turns a raised {kind, message}
-- into the nil, "kind: message" convention.
function Client:_finish(ok, a)
  self:_save_state()
  if ok then
    if a == nil then return true end
    return a
  end
  if type(a) == "table" then return nil, a[1] .. ": " .. a[2] end
  error(a, 0)
end

function Client:_open_call(fn)
  self.calls = self.calls + 1
  self.clock = self.clock + 1
  return self:_finish(pcall(fn))
end

-- Counts the call, ticks the clock, checks the session and, for a metered
-- function, the rate limit, then runs fn with the athlete id.
function Client:_call(token, metered, fn)
  self.calls = self.calls + 1
  self.clock = self.clock + 1
  return self:_finish(pcall(function()
    local me = self:_session(token)
    if metered then self:_meter() end
    return fn(me)
  end))
end

function Client:_session(token)
  local s = type(token) == "string" and self.sessions[token] or nil
  if s == nil then fail("unauthorized", "no such session") end
  if self.ttl > 0 and s.uses >= self.ttl then
    self.sessions[token] = nil
    fail("expired", "session expired")
  end
  s.uses = s.uses + 1
  return s.athlete
end

function Client:_meter()
  if not self.limit then return end
  local most, per = self.limit[1], self.limit[2]
  local w = (self.clock - 1) // per
  if w ~= self.window then
    self.window, self.used = w, 0
  end
  if self.used >= most then fail("rate_limited", "rate limited") end
  self.used = self.used + 1
end

function Client:_fault(op)
  local n = (self.tally[op] or 0) + 1
  self.tally[op] = n
  return self.faults[op .. " " .. n] or ""
end

function Client:_new_id()
  local id = self.next_id
  self.next_id = id + 1
  return id
end

local function get(tbl, key, what)
  local row = is_int(key) and tbl[key] or nil
  if row == nil then fail("not_found", "no " .. what .. " " .. tostring(key)) end
  return row
end

function Client:_athlete(a) return get(self.athletes, a, "athlete") end

function Client:_workout(w) return get(self.workouts, w, "workout") end

function Client:_club(c) return get(self.clubs, c, "club") end

function Client:_exercise(e) return get(self.exercises, e, "exercise") end

function Client:_has_follow(a, b) return find_pair(self.follows, a, b) ~= nil end

function Client:_can_see(me, athlete)
  return athlete == me or not self.athletes[athlete].hidden or self:_has_follow(athlete, me)
end

function Client:_see(me, athlete)
  if not self:_can_see(me, athlete) then fail("denied", "hidden athlete") end
end

local function own(me, athlete)
  if athlete ~= me then fail("denied", "not yours") end
end

function Client:_member(club, athlete)
  for _, m in ipairs(self.members) do
    if m.club == club and m.athlete == athlete then return m end
  end
  return nil
end

function Client:_role(club, athlete)
  local m = self:_member(club, athlete)
  return m and m.role or ""
end

function Client:_has_tag(w, tag) return find_pair(self.tags, w, tag) ~= nil end

-- The athlete whose visibility guards a comment target, or 0 for a club.
function Client:_target(kind, target)
  if kind == "workout" then return self:_workout(target).athlete end
  if kind == "record" then return get(self.records, target, "record").athlete end
  self:_club(target)
  return 0
end

function Client:_sets_of(w)
  return filter(sorted_rows(self.sets), function(s) return s.workout == w end)
end

local function athlete_view(a) return { id = a.id, handle = a.handle, name = a.name, hidden = a.hidden } end

local function exercise_view(e) return { id = e.id, name = e.name, group = e.group } end

function Client:_workout_views(rows)
  local counts = {}
  for _, s in pairs(self.sets) do counts[s.workout] = (counts[s.workout] or 0) + 1 end
  return map(rows, function(w)
    return { id = w.id, athlete = w.athlete, day = w.day, title = w.title, key = w.key, sets = counts[w.id] or 0 }
  end)
end

function Client:_workout_view(w) return self:_workout_views({ w })[1] end

local function set_view(s)
  return { id = s.id, workout = s.workout, exercise = s.exercise, grams = s.grams, reps = s.reps }
end

local function record_view(r)
  return { id = r.id, athlete = r.athlete, exercise = r.exercise, grams = r.grams, reps = r.reps, day = r.day,
    workout = r.workout }
end

function Client:_club_view(c)
  local members = #filter(self.members, function(m) return m.club == c.id end)
  return { id = c.id, name = c.name, owner = c.owner, open = c.open, members = members }
end

local function comment_view(c)
  return { id = c.id, author = c.author, kind = c.kind, target = c.target, day = c.day, text = c.text }
end

local function upload_view(u)
  return { id = u.id, day = u.day, title = u.title, key = u.key, state = u.state, workout = u.workout, lines = #u.lines }
end

-- Raises the athlete's record for the exercise if the set beats it.
function Client:_bump(athlete, exercise, grams, reps, day, workout)
  for _, r in pairs(self.records) do
    if r.athlete == athlete and r.exercise == exercise then
      if grams > r.grams or (grams == r.grams and reps > r.reps) then
        r.grams, r.reps, r.day, r.workout = grams, reps, day, workout
      end
      return
    end
  end
  local id = self:_new_id()
  self.records[id] = { id = id, athlete = athlete, exercise = exercise, grams = grams, reps = reps, day = day,
    workout = workout }
end

function Client:_add_set(w, exercise, grams, reps)
  local id = self:_new_id()
  self.sets[id] = { id = id, workout = w.id, exercise = exercise, grams = grams, reps = reps }
  self:_bump(w.athlete, exercise, grams, reps, w.day, w.id)
  return id
end

function Client:_make_workout(athlete, day, title, key)
  local w = { id = self:_new_id(), athlete = athlete, day = day, title = title, key = key }
  self.workouts[w.id] = w
  return w
end

function Client:_find_athlete(handle)
  for _, a in pairs(self.athletes) do
    if a.handle == handle then return a end
  end
  return nil
end

function Client:_upload(me, upload)
  local u = get(self.uploads, upload, "upload")
  own(me, u.athlete)
  return u
end

local function count_where(list, pred) return #filter(list, pred) end

-- Sessions and the site.

function Client:@@ll_register(«handle, password, name»)
  return self:_open_call(function()
    slug(handle)
    word(password)
    word(name)
    if self:_find_athlete(handle) then fail("conflict", "handle " .. handle .. " taken") end
    local id = self:_new_id()
    self.athletes[id] = { id = id, handle = handle, password = password, name = name, hidden = false }
    return id
  end)
end

function Client:@@ll_login(«handle, password»)
  return self:_open_call(function()
    slug(handle)
    word(password)
    local a = self:_find_athlete(handle)
    if not a or a.password ~= password then fail("denied", "bad credentials") end
    self.logins = self.logins + 1
    local token = "tok" .. self.logins
    self.sessions[token] = { athlete = a.id, uses = 0 }
    return token
  end)
end

function Client:@@ll_logout(«token»)
  return self:_call(token, false, function() self.sessions[token] = nil end)
end

function Client:@@ll_whoami(«token»)
  return self:_call(token, true, function(me) return me end)
end

function Client:@@ll_today(«token»)
  return self:_call(token, true, function() return self.today end)
end

function Client:@@ll_quota(«token»)
  return self:_call(token, false, function()
    if not self.limit then return -1 end
    local most, per = self.limit[1], self.limit[2]
    if (self.clock - 1) // per ~= self.window then return most end
    return most - self.used
  end)
end

function Client:@@ll_retry_after(«token»)
  return self:_call(token, false, function()
    if not self.limit then return 0 end
    local most, per = self.limit[1], self.limit[2]
    local w = (self.clock - 1) // per
    if w ~= self.window or self.used < most then return 0 end
    return (w + 1) * per - self.clock
  end)
end

function Client:@@ll_wait(«token, ticks»)
  return self:_call(token, false, function()
    range(ticks, 1, MAX_WAIT, "ticks")
    self.clock = self.clock + ticks - 1
  end)
end

-- Athletes.

function Client:@@ll_athlete_get(«token, athlete»)
  return self:_call(token, true, function() return athlete_view(self:_athlete(athlete)) end)
end

function Client:@@ll_athlete_find(«token, handle»)
  return self:_call(token, true, function()
    slug(handle)
    local a = self:_find_athlete(handle)
    if not a then fail("not_found", "no athlete " .. handle) end
    return athlete_view(a)
  end)
end

function Client:@@ll_athletes_get_many(«token, ids»)
  return self:_call(token, true, function()
    return map(id_list(ids, BATCH_MAX), function(a) return athlete_view(self:_athlete(a)) end)
  end)
end

function Client:@@ll_athletes_list(«token, cursor, limit»)
  return self:_call(token, true, function()
    local off = cursor_offset(cursor, limit)
    return slice(map(sorted_rows(self.athletes), athlete_view), off, limit)
  end)
end

function Client:@@ll_athletes_search(«token, prefix, cursor, limit»)
  return self:_call(token, true, function()
    local off = cursor_offset(cursor, limit)
    if prefix ~= "" then slug(prefix) end
    local rows = filter(values(self.athletes), function(a) return a.handle:sub(1, #prefix) == prefix end)
    table.sort(rows, function(a, b) return a.handle < b.handle end)
    return slice(map(rows, athlete_view), off, limit)
  end)
end

function Client:@@ll_athlete_rename(«token, name»)
  return self:_call(token, true, function(me)
    word(name)
    self.athletes[me].name = name
  end)
end

function Client:@@ll_athlete_set_hidden(«token, hidden»)
  return self:_call(token, true, function(me)
    if type(hidden) ~= "boolean" then fail("invalid", "bad flag") end
    self.athletes[me].hidden = hidden
  end)
end

function Client:@@ll_athlete_stats(«token, athlete»)
  return self:_call(token, true, function(me)
    self:_athlete(athlete)
    self:_see(me, athlete)
    local ws, nw = {}, 0
    for _, w in pairs(self.workouts) do
      if w.athlete == athlete then
        ws[w.id] = true
        nw = nw + 1
      end
    end
    local nsets, volume = 0, 0
    for _, s in pairs(self.sets) do
      if ws[s.workout] then
        nsets = nsets + 1
        volume = volume + s.grams * s.reps
      end
    end
    local records = count_where(values(self.records), function(r) return r.athlete == athlete end)
    return { workouts = nw, sets = nsets, volume = volume, records = records }
  end)
end

-- Exercises.

function Client:@@ll_exercise_get(«token, exercise»)
  return self:_call(token, true, function() return exercise_view(self:_exercise(exercise)) end)
end

function Client:@@ll_exercise_find(«token, name»)
  return self:_call(token, true, function()
    slug(name)
    for _, e in pairs(self.exercises) do
      if e.name == name then return exercise_view(e) end
    end
    fail("not_found", "no exercise " .. name)
  end)
end

function Client:@@ll_exercises_get_many(«token, ids»)
  return self:_call(token, true, function()
    return map(id_list(ids, BATCH_MAX), function(e) return exercise_view(self:_exercise(e)) end)
  end)
end

function Client:@@ll_exercises_list(«token, cursor, limit»)
  return self:_call(token, true, function()
    local off = cursor_offset(cursor, limit)
    return slice(map(sorted_rows(self.exercises), exercise_view), off, limit)
  end)
end

function Client:@@ll_exercises_in_group(«token, group, cursor, limit»)
  return self:_call(token, true, function()
    local off = cursor_offset(cursor, limit)
    slug(group)
    local rows = filter(values(self.exercises), function(e) return e.group == group end)
    table.sort(rows, function(a, b) return a.name < b.name end)
    return slice(map(rows, exercise_view), off, limit)
  end)
end

function Client:@@ll_exercise_create(«token, name, group»)
  return self:_call(token, true, function()
    slug(name)
    slug(group)
    for _, e in pairs(self.exercises) do
      if e.name == name then fail("conflict", "exercise " .. name .. " exists") end
    end
    local id = self:_new_id()
    self.exercises[id] = { id = id, name = name, group = group }
    return id
  end)
end

-- Workouts.

function Client:@@ll_workout_create(«token, day, title»)
  return self:_call(token, true, function(me)
    check_day(day)
    word(title)
    return self:_make_workout(me, day, title, "").id
  end)
end

function Client:@@ll_workout_get(«token, workout»)
  return self:_call(token, true, function(me)
    local w = self:_workout(workout)
    self:_see(me, w.athlete)
    return self:_workout_view(w)
  end)
end

function Client:@@ll_workout_find(«token, athlete, key»)
  return self:_call(token, true, function(me)
    word(key)
    self:_athlete(athlete)
    self:_see(me, athlete)
    for _, w in pairs(self.workouts) do
      if w.athlete == athlete and w.key == key then return self:_workout_view(w) end
    end
    fail("not_found", "no workout with key " .. key)
  end)
end

function Client:@@ll_workouts_get_many(«token, ids»)
  return self:_call(token, true, function(me)
    local rows = map(id_list(ids, BATCH_MAX), function(w) return self:_workout(w) end)
    for _, w in ipairs(rows) do self:_see(me, w.athlete) end
    return self:_workout_views(rows)
  end)
end

function Client:@@ll_workouts_list(«token, athlete, first, last, cursor, limit»)
  return self:_call(token, true, function(me)
    local off = cursor_offset(cursor, limit)
    check_day(first)
    check_day(last)
    if first > last then fail("invalid", "first day after last") end
    self:_athlete(athlete)
    self:_see(me, athlete)
    local rows = filter(values(self.workouts), function(w)
      return w.athlete == athlete and w.day >= first and w.day <= last
    end)
    table.sort(rows, function(a, b)
      if a.day ~= b.day then return a.day < b.day end
      return a.id < b.id
    end)
    return slice(self:_workout_views(rows), off, limit)
  end)
end

function Client:@@ll_feed(«token, cursor, limit»)
  return self:_call(token, true, function(me)
    local off = cursor_offset(cursor, limit)
    local rows = filter(values(self.workouts), function(w)
      return self:_has_follow(me, w.athlete) and self:_can_see(me, w.athlete)
    end)
    table.sort(rows, function(a, b)
      if a.day ~= b.day then return a.day > b.day end
      return a.id > b.id
    end)
    return slice(self:_workout_views(rows), off, limit)
  end)
end

function Client:@@ll_workout_rename(«token, workout, title»)
  return self:_call(token, true, function(me)
    word(title)
    local w = self:_workout(workout)
    own(me, w.athlete)
    w.title = title
  end)
end

function Client:@@ll_workout_move(«token, workout, day»)
  return self:_call(token, true, function(me)
    check_day(day)
    local w = self:_workout(workout)
    own(me, w.athlete)
    w.day = day
  end)
end

function Client:@@ll_workout_delete(«token, workout»)
  return self:_call(token, true, function(me)
    local w = self:_workout(workout)
    own(me, w.athlete)
    self.workouts[w.id] = nil
    for _, s in ipairs(self:_sets_of(w.id)) do self.sets[s.id] = nil end
    self.tags = filter(self.tags, function(t) return t[1] ~= w.id end)
    for _, c in ipairs(values(self.comments)) do
      if c.kind == "workout" and c.target == w.id then self.comments[c.id] = nil end
    end
  end)
end

function Client:@@ll_workout_copy(«token, workout, day»)
  return self:_call(token, true, function(me)
    check_day(day)
    local src = self:_workout(workout)
    self:_see(me, src.athlete)
    local w = self:_make_workout(me, day, src.title, "")
    for _, s in ipairs(self:_sets_of(src.id)) do self:_add_set(w, s.exercise, s.grams, s.reps) end
    return w.id
  end)
end

function Client:@@ll_workout_tag(«token, workout, tag»)
  return self:_call(token, true, function(me)
    slug(tag)
    local w = self:_workout(workout)
    own(me, w.athlete)
    if self:_has_tag(w.id, tag) then fail("conflict", "already tagged " .. tag) end
    if count_where(self.tags, function(t) return t[1] == w.id end) >= TAGS_MAX then
      fail("conflict", "too many tags")
    end
    self.tags[#self.tags + 1] = { w.id, tag }
  end)
end

function Client:@@ll_workout_untag(«token, workout, tag»)
  return self:_call(token, true, function(me)
    slug(tag)
    local w = self:_workout(workout)
    own(me, w.athlete)
    local i = find_pair(self.tags, w.id, tag)
    if not i then fail("not_found", "not tagged " .. tag) end
    table.remove(self.tags, i)
  end)
end

function Client:@@ll_workout_tags(«token, workout»)
  return self:_call(token, true, function(me)
    local w = self:_workout(workout)
    self:_see(me, w.athlete)
    local out = {}
    for _, t in ipairs(self.tags) do
      if t[1] == w.id then out[#out + 1] = t[2] end
    end
    table.sort(out)
    return out
  end)
end

function Client:@@ll_workouts_tagged(«token, athlete, tag, cursor, limit»)
  return self:_call(token, true, function(me)
    local off = cursor_offset(cursor, limit)
    slug(tag)
    self:_athlete(athlete)
    self:_see(me, athlete)
    local rows = filter(sorted_rows(self.workouts), function(w)
      return w.athlete == athlete and self:_has_tag(w.id, tag)
    end)
    return slice(self:_workout_views(rows), off, limit)
  end)
end

-- Sets.

function Client:@@ll_set_add(«token, workout, exercise, grams, reps»)
  return self:_call(token, true, function(me)
    check_load(grams, reps)
    local w = self:_workout(workout)
    self:_exercise(exercise)
    own(me, w.athlete)
    if #self:_sets_of(w.id) >= SETS_MAX then fail("conflict", "workout is full") end
    return self:_add_set(w, exercise, grams, reps)
  end)
end

function Client:@@ll_set_get(«token, set»)
  return self:_call(token, true, function(me)
    local s = get(self.sets, set, "set")
    self:_see(me, self.workouts[s.workout].athlete)
    return set_view(s)
  end)
end

function Client:@@ll_set_update(«token, set, grams, reps»)
  return self:_call(token, true, function(me)
    check_load(grams, reps)
    local s = get(self.sets, set, "set")
    local w = self.workouts[s.workout]
    own(me, w.athlete)
    s.grams, s.reps = grams, reps
    self:_bump(w.athlete, s.exercise, grams, reps, w.day, w.id)
  end)
end

function Client:@@ll_set_delete(«token, set»)
  return self:_call(token, true, function(me)
    local s = get(self.sets, set, "set")
    own(me, self.workouts[s.workout].athlete)
    self.sets[s.id] = nil
  end)
end

function Client:@@ll_sets_list(«token, workout, cursor, limit»)
  return self:_call(token, true, function(me)
    local off = cursor_offset(cursor, limit)
    local w = self:_workout(workout)
    self:_see(me, w.athlete)
    return slice(map(self:_sets_of(w.id), set_view), off, limit)
  end)
end

function Client:@@ll_sets_for_workouts(«token, ids»)
  return self:_call(token, true, function(me)
    local rows = map(id_list(ids, SET_BATCH_MAX), function(w) return self:_workout(w) end)
    for _, w in ipairs(rows) do self:_see(me, w.athlete) end
    local out = {}
    for _, w in ipairs(rows) do
      for _, s in ipairs(self:_sets_of(w.id)) do out[#out + 1] = set_view(s) end
    end
    return out
  end)
end

function Client:@@ll_sets_by_exercise(«token, athlete, exercise, cursor, limit»)
  return self:_call(token, true, function(me)
    local off = cursor_offset(cursor, limit)
    self:_athlete(athlete)
    self:_exercise(exercise)
    self:_see(me, athlete)
    local rows = filter(sorted_rows(self.sets), function(s)
      return s.exercise == exercise and self.workouts[s.workout].athlete == athlete
    end)
    return slice(map(rows, set_view), off, limit)
  end)
end

-- Personal records.

local function by_exercise(a, b) return a.exercise < b.exercise end

function Client:@@ll_record_get(«token, record»)
  return self:_call(token, true, function(me)
    local r = get(self.records, record, "record")
    self:_see(me, r.athlete)
    return record_view(r)
  end)
end

function Client:@@ll_record_find(«token, athlete, exercise»)
  return self:_call(token, true, function(me)
    self:_athlete(athlete)
    self:_exercise(exercise)
    self:_see(me, athlete)
    for _, r in pairs(self.records) do
      if r.athlete == athlete and r.exercise == exercise then return record_view(r) end
    end
    fail("not_found", "no record")
  end)
end

function Client:@@ll_records_get_many(«token, ids»)
  return self:_call(token, true, function(me)
    local rows = map(id_list(ids, BATCH_MAX), function(r) return get(self.records, r, "record") end)
    for _, r in ipairs(rows) do self:_see(me, r.athlete) end
    return map(rows, record_view)
  end)
end

function Client:@@ll_records_list(«token, athlete, cursor, limit»)
  return self:_call(token, true, function(me)
    local off = cursor_offset(cursor, limit)
    self:_athlete(athlete)
    self:_see(me, athlete)
    local rows = filter(values(self.records), function(r) return r.athlete == athlete end)
    table.sort(rows, by_exercise)
    return slice(map(rows, record_view), off, limit)
  end)
end

function Client:@@ll_records_since(«token, athlete, day, cursor, limit»)
  return self:_call(token, true, function(me)
    local off = cursor_offset(cursor, limit)
    check_day(day)
    self:_athlete(athlete)
    self:_see(me, athlete)
    local rows = filter(values(self.records), function(r) return r.athlete == athlete and r.day >= day end)
    table.sort(rows, by_exercise)
    return slice(map(rows, record_view), off, limit)
  end)
end

-- Clubs.

function Client:_club_id_by_name(name)
  for _, c in pairs(self.clubs) do
    if c.name == name then return c end
  end
  return nil
end

function Client:_is_admin(club, athlete)
  local role = self:_role(club, athlete)
  return role == "owner" or role == "admin"
end

function Client:_drop_member(club, athlete)
  self.members = filter(self.members, function(m) return not (m.club == club and m.athlete == athlete) end)
end

function Client:@@ll_club_create(«token, name, open»)
  return self:_call(token, true, function(me)
    slug(name)
    if type(open) ~= "boolean" then fail("invalid", "bad flag") end
    if self:_club_id_by_name(name) then fail("conflict", "club " .. name .. " exists") end
    local id = self:_new_id()
    self.clubs[id] = { id = id, name = name, owner = me, open = open }
    self.members[#self.members + 1] = { club = id, athlete = me, role = "owner", since = self.today }
    return id
  end)
end

function Client:@@ll_club_get(«token, club»)
  return self:_call(token, true, function() return self:_club_view(self:_club(club)) end)
end

function Client:@@ll_club_find(«token, name»)
  return self:_call(token, true, function()
    slug(name)
    local c = self:_club_id_by_name(name)
    if not c then fail("not_found", "no club " .. name) end
    return self:_club_view(c)
  end)
end

function Client:@@ll_clubs_list(«token, cursor, limit»)
  return self:_call(token, true, function()
    local off = cursor_offset(cursor, limit)
    return slice(map(sorted_rows(self.clubs), function(c) return self:_club_view(c) end), off, limit)
  end)
end

function Client:@@ll_clubs_of(«token, athlete, cursor, limit»)
  return self:_call(token, true, function()
    local off = cursor_offset(cursor, limit)
    self:_athlete(athlete)
    local rows = {}
    for _, m in ipairs(self.members) do
      if m.athlete == athlete then rows[#rows + 1] = self.clubs[m.club] end
    end
    table.sort(rows, by_id)
    return slice(map(rows, function(c) return self:_club_view(c) end), off, limit)
  end)
end

function Client:@@ll_club_join(«token, club»)
  return self:_call(token, true, function(me)
    local c = self:_club(club)
    local member = self:_member(c.id, me) ~= nil
    local invited = find_pair(self.invites, c.id, me)
    if not (c.open or member or invited) then fail("denied", "club is closed") end
    if member then fail("conflict", "already a member") end
    if invited then table.remove(self.invites, invited) end
    self.members[#self.members + 1] = { club = c.id, athlete = me, role = "member", since = self.today }
  end)
end

function Client:@@ll_club_leave(«token, club»)
  return self:_call(token, true, function(me)
    local c = self:_club(club)
    local role = self:_role(c.id, me)
    if role == "" then fail("not_found", "not a member") end
    if role == "owner" then fail("conflict", "the owner cannot leave") end
    self:_drop_member(c.id, me)
  end)
end

function Client:@@ll_club_members(«token, club, cursor, limit»)
  return self:_call(token, true, function()
    local off = cursor_offset(cursor, limit)
    local c = self:_club(club)
    local rows = filter(self.members, function(m) return m.club == c.id end)
    table.sort(rows, function(a, b) return a.athlete < b.athlete end)
    return slice(map(rows, function(m) return { athlete = m.athlete, role = m.role, since = m.since } end), off, limit)
  end)
end

function Client:@@ll_club_role(«token, club, athlete»)
  return self:_call(token, true, function()
    local c = self:_club(club)
    self:_athlete(athlete)
    local role = self:_role(c.id, athlete)
    if role == "" then fail("not_found", "not a member") end
    return role
  end)
end

function Client:@@ll_club_set_role(«token, club, athlete, role»)
  return self:_call(token, true, function(me)
    if role ~= "admin" and role ~= "member" then fail("invalid", "bad role " .. tostring(role)) end
    local c = self:_club(club)
    self:_athlete(athlete)
    local m = self:_member(c.id, athlete)
    if not m then fail("not_found", "not a member") end
    if c.owner ~= me then fail("denied", "not the owner") end
    if athlete == c.owner then fail("conflict", "the owner keeps its role") end
    m.role = role
  end)
end

function Client:@@ll_club_kick(«token, club, athlete»)
  return self:_call(token, true, function(me)
    local c = self:_club(club)
    self:_athlete(athlete)
    local target = self:_role(c.id, athlete)
    if target == "" then fail("not_found", "not a member") end
    local mine = self:_role(c.id, me)
    if not (mine == "owner" or (mine == "admin" and target == "member")) then fail("denied", "not allowed") end
    if target == "owner" then fail("conflict", "the owner cannot be removed") end
    self:_drop_member(c.id, athlete)
  end)
end

function Client:@@ll_club_invite(«token, club, athlete»)
  return self:_call(token, true, function(me)
    local c = self:_club(club)
    self:_athlete(athlete)
    if not self:_is_admin(c.id, me) then fail("denied", "not an admin") end
    if self:_role(c.id, athlete) ~= "" or find_pair(self.invites, c.id, athlete) then
      fail("conflict", "already a member or invited")
    end
    self.invites[#self.invites + 1] = { c.id, athlete }
  end)
end

function Client:@@ll_club_invites(«token, club, cursor, limit»)
  return self:_call(token, true, function(me)
    local off = cursor_offset(cursor, limit)
    local c = self:_club(club)
    if not self:_is_admin(c.id, me) then fail("denied", "not an admin") end
    local ids = {}
    for _, p in ipairs(self.invites) do
      if p[1] == c.id then ids[#ids + 1] = p[2] end
    end
    table.sort(ids)
    return slice(ids, off, limit)
  end)
end

function Client:@@ll_club_rename(«token, club, name»)
  return self:_call(token, true, function(me)
    slug(name)
    local c = self:_club(club)
    if c.owner ~= me then fail("denied", "not the owner") end
    if self:_club_id_by_name(name) then fail("conflict", "club " .. name .. " exists") end
    c.name = name
  end)
end

function Client:@@ll_club_transfer(«token, club, athlete»)
  return self:_call(token, true, function(me)
    local c = self:_club(club)
    self:_athlete(athlete)
    local m = self:_member(c.id, athlete)
    if not m then fail("not_found", "not a member") end
    if c.owner ~= me then fail("denied", "not the owner") end
    if athlete == me then fail("conflict", "already the owner") end
    self:_member(c.id, me).role = "admin"
    m.role = "owner"
    c.owner = athlete
  end)
end

-- Comments.

function Client:_see_target(me, kind, target)
  local owner = self:_target(kind, target)
  if owner ~= 0 then self:_see(me, owner) end
end

function Client:@@ll_comment_post(«token, kind, target, text»)
  return self:_call(token, true, function(me)
    check_kind(kind)
    check_text(text)
    local owner = self:_target(kind, target)
    if kind == "club" then
      if self:_role(target, me) == "" then fail("denied", "not a member") end
    else
      self:_see(me, owner)
    end
    local fault = self:_fault("post")
    if fault == "retryable" or fault == "failed" then fail("retryable", "try again") end
    local id = self:_new_id()
    self.comments[id] = { id = id, author = me, kind = kind, target = target, day = self.today, text = text }
    if fault == "lost" then fail("retryable", "try again") end
    return id
  end)
end

function Client:@@ll_comment_get(«token, comment»)
  return self:_call(token, true, function(me)
    local c = get(self.comments, comment, "comment")
    self:_see_target(me, c.kind, c.target)
    return comment_view(c)
  end)
end

function Client:@@ll_comment_edit(«token, comment, text»)
  return self:_call(token, true, function(me)
    check_text(text)
    local c = get(self.comments, comment, "comment")
    own(me, c.author)
    c.text = text
  end)
end

function Client:@@ll_comment_delete(«token, comment»)
  return self:_call(token, true, function(me)
    local c = get(self.comments, comment, "comment")
    local owner = self:_target(c.kind, c.target)
    local allowed
    if c.kind == "club" then
      allowed = self:_is_admin(c.target, me)
    else
      allowed = owner == me
    end
    if c.author ~= me and not allowed then fail("denied", "not allowed") end
    self.comments[c.id] = nil
  end)
end

function Client:@@ll_comments_list(«token, kind, target, cursor, limit»)
  return self:_call(token, true, function(me)
    local off = cursor_offset(cursor, limit)
    check_kind(kind)
    self:_see_target(me, kind, target)
    local rows = filter(sorted_rows(self.comments), function(c) return c.kind == kind and c.target == target end)
    return slice(map(rows, comment_view), off, limit)
  end)
end

function Client:@@ll_comments_by(«token, athlete, cursor, limit»)
  return self:_call(token, true, function(me)
    local off = cursor_offset(cursor, limit)
    self:_athlete(athlete)
    local rows = filter(sorted_rows(self.comments), function(c)
      local owner = self:_target(c.kind, c.target)
      return c.author == athlete and (owner == 0 or self:_can_see(me, owner))
    end)
    return slice(map(rows, comment_view), off, limit)
  end)
end

function Client:@@ll_comments_count(«token, kind, target»)
  return self:_call(token, true, function(me)
    check_kind(kind)
    self:_see_target(me, kind, target)
    return count_where(values(self.comments), function(c) return c.kind == kind and c.target == target end)
  end)
end

-- Follows.

function Client:@@ll_follow(«token, athlete»)
  return self:_call(token, true, function(me)
    self:_athlete(athlete)
    if athlete == me or self:_has_follow(me, athlete) then fail("conflict", "cannot follow") end
    self.follows[#self.follows + 1] = { me, athlete }
  end)
end

function Client:@@ll_unfollow(«token, athlete»)
  return self:_call(token, true, function(me)
    self:_athlete(athlete)
    local i = find_pair(self.follows, me, athlete)
    if not i then fail("not_found", "not following") end
    table.remove(self.follows, i)
  end)
end

function Client:_follow_ids(athlete, side, cursor, limit)
  local off = cursor_offset(cursor, limit)
  self:_athlete(athlete)
  local ids = {}
  for _, p in ipairs(self.follows) do
    if p[3 - side] == athlete then ids[#ids + 1] = p[side] end
  end
  table.sort(ids)
  return slice(ids, off, limit)
end

function Client:@@ll_followers(«token, athlete, cursor, limit»)
  return self:_call(token, true, function() return self:_follow_ids(athlete, 1, cursor, limit) end)
end

function Client:@@ll_following(«token, athlete, cursor, limit»)
  return self:_call(token, true, function() return self:_follow_ids(athlete, 2, cursor, limit) end)
end

function Client:@@ll_follows(«token, follower, followee»)
  return self:_call(token, true, function()
    self:_athlete(follower)
    self:_athlete(followee)
    return self:_has_follow(follower, followee)
  end)
end

-- Uploads.

function Client:@@ll_upload_begin(«token, day, title, key»)
  return self:_call(token, true, function(me)
    check_day(day)
    word(title)
    if key ~= "" then
      word(key)
      for _, w in pairs(self.workouts) do
        if w.athlete == me and w.key == key then fail("conflict", "key " .. key .. " in use") end
      end
      for _, u in pairs(self.uploads) do
        if u.athlete == me and u.key == key and u.state ~= "committed" then
          fail("conflict", "key " .. key .. " in use")
        end
      end
    end
    local fault = self:_fault("begin")
    if fault == "retryable" or fault == "failed" then fail("retryable", "try again") end
    local id = self:_new_id()
    self.uploads[id] = { id = id, athlete = me, day = day, title = title, key = key, state = "open", workout = 0,
      lines = {} }
    if fault == "lost" then fail("retryable", "try again") end
    return id
  end)
end

function Client:@@ll_upload_add(«token, upload, exercise, grams, reps»)
  return self:_call(token, true, function(me)
    check_load(grams, reps)
    local u = get(self.uploads, upload, "upload")
    self:_exercise(exercise)
    own(me, u.athlete)
    if u.state ~= "open" then fail("conflict", "upload is " .. u.state) end
    if #u.lines >= SETS_MAX then fail("conflict", "upload is full") end
    local fault = self:_fault("add")
    if fault == "retryable" then fail("retryable", "try again") end
    if fault == "failed" then
      u.state = "failed"
      fail("failed", "upload damaged")
    end
    u.lines[#u.lines + 1] = { exercise, grams, reps }
    if fault == "lost" then fail("retryable", "try again") end
    return #u.lines
  end)
end

function Client:@@ll_upload_commit(«token, upload»)
  return self:_call(token, true, function(me)
    local u = self:_upload(me, upload)
    if u.state ~= "open" then fail("conflict", "upload is " .. u.state) end
    if #u.lines == 0 then fail("conflict", "upload is empty") end
    local fault = self:_fault("commit")
    if fault == "retryable" then fail("retryable", "try again") end
    if fault == "failed" then
      u.state = "failed"
      fail("failed", "upload damaged")
    end
    local w = self:_make_workout(me, u.day, u.title, u.key)
    for _, l in ipairs(u.lines) do self:_add_set(w, l[1], l[2], l[3]) end
    u.state, u.workout, u.lines = "committed", w.id, {}
    if fault == "lost" then fail("retryable", "try again") end
    return w.id
  end)
end

function Client:@@ll_upload_abort(«token, upload»)
  return self:_call(token, true, function(me)
    local u = self:_upload(me, upload)
    if u.state == "committed" then fail("conflict", "upload is committed") end
    self.uploads[u.id] = nil
  end)
end

function Client:@@ll_upload_get(«token, upload»)
  return self:_call(token, true, function(me) return upload_view(self:_upload(me, upload)) end)
end

function Client:@@ll_uploads_list(«token, cursor, limit»)
  return self:_call(token, true, function(me)
    local off = cursor_offset(cursor, limit)
    local rows = filter(sorted_rows(self.uploads), function(u) return u.athlete == me end)
    return slice(map(rows, upload_view), off, limit)
  end)
end

-- Loads the site. Not counted as a call.
function M.connect()
  local text = ""
  local f = io.open(FIXTURE, "r")
  if f then
    text = f:read("a")
    f:close()
  end
  local db = parse(text)
  local top = 0
  for _, tbl in ipairs({ db.athletes, db.exercises, db.workouts, db.sets, db.records, db.clubs, db.comments, db.uploads }) do
    for id in pairs(tbl) do
      if id > top then top = id end
    end
  end
  return setmetatable({
    athletes = db.athletes, exercises = db.exercises, workouts = db.workouts, sets = db.sets, records = db.records,
    clubs = db.clubs, comments = db.comments, uploads = db.uploads, tags = db.tags, members = db.members,
    invites = db.invites, follows = db.follows, today = db.today, limit = db.limit, ttl = db.ttl, faults = db.faults,
    next_id = math.max(db.ids, top + 1), sessions = {}, logins = 0, clock = 0, window = -1, used = 0, tally = {},
    save = STATE, calls = 0,
  }, Client)
end

return M
