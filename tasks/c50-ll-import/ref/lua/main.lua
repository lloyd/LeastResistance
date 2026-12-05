local liftlog = require("liftlog")

local function kind(err) return err:match("^([%w_]+):") end

-- Makes calls with a token, riding out the rate limit, expired tokens and
-- retryable trouble, which on this site never takes effect. call returns
-- what fn returns: a value, or nil and an error.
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
    elseif k ~= "retryable" then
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

local out = {}
local function emit(line) out[#out + 1] = line .. "\n" end

local me = assert(s:call(function(token) return client:@@ll_whoami(«token») end))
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
  for _, x in ipairs(w.sets) do
    if not exercise_id(x.name) then return key .. ": unknown exercise " .. x.name end
  end
  local upload, b_err = s:call(function(token) return client:@@ll_upload_begin(«token, w.day, w.title, key») end)
  if not upload then
    if kind(b_err) == "invalid" then return key .. ": invalid" end
    error(b_err)
  end
  for _, x in ipairs(w.sets) do
    local ex = exercises[x.name]
    local ok, a_err = s:call(function(token) return client:@@ll_upload_add(«token, upload, ex, x.grams, x.reps») end)
    if not ok then
      if kind(a_err) ~= "invalid" then error(a_err) end
      assert(s:call(function(token) return client:@@ll_upload_abort(«token, upload») end))
      return key .. ": invalid"
    end
  end
  local workout = assert(s:call(function(token) return client:@@ll_upload_commit(«token, upload») end))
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
