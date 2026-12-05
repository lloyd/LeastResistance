local liftlog = require("liftlog")

local ATTEMPTS = 3

local function kind(err) return err:match("^([%w_]+):") end

-- Makes calls with a token, riding out the rate limit and expired tokens.
-- call returns what fn returns: a value, or nil and an error.
local Session = {}
Session.__index = Session

function Session.new(client, handle, password)
  local token, err = client:@@ll_login(«handle, password»)
  if not token then return nil, err end
  return setmetatable({ client = client, handle = handle, password = password, token = token }, Session)
end

function Session:call(fn)
  while true do
    local v, err = fn(self.token)
    if v ~= nil then return v end
    local k = kind(err)
    if k == "rate_limited" then
      local ticks = assert(self:call(function(token) return self.client:@@ll_retry_after(«token») end))
      if ticks > 0 then assert(self:call(function(token) return self.client:@@ll_wait(«token, ticks») end)) end
    elseif k == "expired" then
      self.token = assert(self.client:@@ll_login(«self.handle, self.password»))
    else
      return nil, err
    end
  end
end

local function parse(lines)
  local workouts = {}
  for i = 2, #lines do
    local f = {}
    for w in lines[i]:gmatch("%S+") do f[#f + 1] = w end
    if f[1] == "workout" then
      workouts[#workouts + 1] = { key = f[2], day = tonumber(f[3]), title = f[4], sets = {} }
    elseif f[1] == "set" and #workouts > 0 then
      local sets = workouts[#workouts].sets
      sets[#sets + 1] = { name = f[2], grams = tonumber(f[3]), reps = tonumber(f[4]) }
    end
  end
  return workouts
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
local handle, password = lines[1]:match("^login%s+(%S+)%s+(%S+)")
local client = liftlog.connect()
local s, err = Session.new(client, handle, password)
if not s then
  if kind(err) ~= "denied" then error(err) end
  io.write("login denied\n")
  return
end

local function uploads()
  local items, cursor = {}, ""
  repeat
    local page = assert(s:call(function(token) return client:@@ll_uploads_list(«token, cursor, 50») end))
    for _, u in ipairs(page[1]) do items[#items + 1] = u end
    cursor = page[2]
  until cursor == ""
  return items
end

local function abort(upload)
  assert(s:call(function(token) return client:@@ll_upload_abort(«token, upload») end))
end

-- Each step returns its result, or nil and the kind of failure that ends
-- the attempt: "invalid" or "broken".
local function begin(day, title, key)
  local lost = false
  while true do
    local id, e = s:call(function(token) return client:@@ll_upload_begin(«token, day, title, key») end)
    if id then return id end
    local k = kind(e)
    if k == "retryable" then
      lost = true
    elseif k == "conflict" and lost then
      -- Only an earlier attempt whose answer was lost holds the key now.
      for _, u in ipairs(uploads()) do
        if u.key == key and u.state == "open" then return u.id end
      end
      error("lost upload not found")
    elseif k == "invalid" then
      return nil, "invalid"
    else
      error(e)
    end
  end
end

local function add(upload, have, exercise, grams, reps)
  while true do
    local n, e = s:call(function(token) return client:@@ll_upload_add(«token, upload, exercise, grams, reps») end)
    if n then return n end
    local k = kind(e)
    if k == "failed" then return nil, "broken" end
    if k == "invalid" then return nil, "invalid" end
    if k ~= "retryable" then error(e) end
    local u = assert(s:call(function(token) return client:@@ll_upload_get(«token, upload») end))
    if u.lines == have + 1 then return have + 1 end
  end
end

local function commit(upload)
  local retried = false
  while true do
    local w, e = s:call(function(token) return client:@@ll_upload_commit(«token, upload») end)
    if w then return w end
    local k = kind(e)
    if k == "failed" then return nil, "broken" end
    if k == "retryable" then
      retried = true
    elseif k == "conflict" and retried then
      return assert(s:call(function(token) return client:@@ll_upload_get(«token, upload») end)).workout
    else
      error(e)
    end
  end
end

-- The new workout's id, or nil and "invalid", or nil and "failed" once every
-- attempt has failed.
local function run(day, title, key, sets)
  for _ = 1, ATTEMPTS do
    local upload, why = begin(day, title, key)
    if not upload then return nil, why end
    for i, x in ipairs(sets) do
      local lines_now
      lines_now, why = add(upload, i - 1, x.exercise, x.grams, x.reps)
      if not lines_now then break end
    end
    local workout
    if not why then workout, why = commit(upload) end
    if workout then return workout end
    abort(upload)
    if why == "invalid" then return nil, why end
  end
  return nil, "failed"
end

local out = {}
local function emit(line) out[#out + 1] = line .. "\n" end

local me = assert(s:call(function(token) return client:@@ll_whoami(«token») end))
for _, u in ipairs(uploads()) do
  if u.state ~= "committed" then
    abort(u.id)
    emit("aborted " .. u.id)
  end
end

local exercises = {}
local function exercise_id(name)
  if exercises[name] == nil then
    local e, e_err = s:call(function(token) return client:@@ll_exercise_find(«token, name») end)
    if e then
      exercises[name] = e.id
    elseif kind(e_err) == "not_found" or kind(e_err) == "invalid" then
      exercises[name] = false
    else
      error(e_err)
    end
  end
  return exercises[name]
end

-- Imports one workout and returns the line to print for it.
local function import(w)
  local key = w.key
  local found, f_err = s:call(function(token) return client:@@ll_workout_find(«token, me, key») end)
  if found then return key .. ": exists as " .. found.id end
  if kind(f_err) == "invalid" then return key .. ": invalid" end
  if kind(f_err) ~= "not_found" then error(f_err) end
  if #w.sets == 0 then return key .. ": empty" end
  local sets = {}
  for i, x in ipairs(w.sets) do
    local id = exercise_id(x.name)
    if not id then return key .. ": unknown exercise " .. x.name end
    sets[i] = { exercise = id, grams = x.grams, reps = x.reps }
  end
  local workout, why = run(w.day, w.title, key, sets)
  if not workout then return key .. ": " .. why end
  return key .. ": imported as " .. workout, true
end

local imported = 0
for _, w in ipairs(parse(lines)) do
  local line, done = import(w)
  emit(line)
  if done then imported = imported + 1 end
end
emit("imported " .. imported)
io.write(table.concat(out))
