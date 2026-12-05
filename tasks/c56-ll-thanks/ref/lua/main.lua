local liftlog = require("liftlog")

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

-- Reads every page; fetch(token, cursor) returns a page, or nil and an error.
function Session:pages(fetch)
  local items, cursor = {}, ""
  repeat
    local page, err = self:call(function(token) return fetch(token, cursor) end)
    if not page then return nil, err end
    for _, x in ipairs(page[1]) do items[#items + 1] = x end
    cursor = page[2]
  until cursor == ""
  return items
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
local me = assert(s:call(function(token) return client:@@ll_whoami(«token») end))

local function comments(workout)
  return assert(s:pages(function(token, cursor)
    return client:@@ll_comments_list(«token, "workout", workout, cursor, 50»)
  end))
end

-- Posts a reply exactly once and returns its id.
local function reply(workout, text)
  while true do
    local id, e = s:call(function(token) return client:@@ll_comment_post(«token, "workout", workout, text») end)
    if id then return id end
    if kind(e) ~= "retryable" then error(e) end
    -- A lost answer still left the reply behind.
    for _, k in ipairs(comments(workout)) do
      if k.author == me and k.text == text then return k.id end
    end
  end
end

local function thank(first, last, out)
  local head = string.format("thank %d %d", first, last)
  local workouts, e = s:pages(function(token, cursor)
    return client:@@ll_workouts_list(«token, me, first, last, cursor, 50»)
  end)
  if not workouts then
    if kind(e) ~= "invalid" then error(e) end
    out[#out + 1] = head .. ": bad range"
    return
  end
  local threads, authors, seen = {}, {}, {}
  for i, w in ipairs(workouts) do
    threads[i] = comments(w.id)
    for _, k in ipairs(threads[i]) do
      if k.author ~= me and not seen[k.author] then
        seen[k.author] = true
        authors[#authors + 1] = k.author
      end
    end
  end
  table.sort(authors)
  local handles = {}
  for i = 1, #authors, 50 do
    local ids = table.move(authors, i, math.min(i + 49, #authors), 1, {})
    for _, a in ipairs(assert(s:call(function(token) return client:@@ll_athletes_get_many(«token, ids») end))) do
      handles[a.id] = a.handle
    end
  end
  local replied, removed = 0, 0
  for i, w in ipairs(workouts) do
    local want, order, kept = {}, {}, {}
    for _, k in ipairs(threads[i]) do
      if k.author ~= me then
        local text = string.format("thanks @%s re #%d", handles[k.author], k.id)
        want[text] = k.id
        order[#order + 1] = text
      end
    end
    for _, k in ipairs(threads[i]) do
      if k.author == me and k.text:sub(1, 8) == "thanks @" then
        if want[k.text] and not kept[k.text] then
          kept[k.text] = true
        else
          assert(s:call(function(token) return client:@@ll_comment_delete(«token, k.id») end))
          removed = removed + 1
          out[#out + 1] = "removed " .. k.id
        end
      end
    end
    for _, text in ipairs(order) do
      if not kept[text] then
        out[#out + 1] = string.format("reply %d to %d", reply(w.id, text), want[text])
        replied = replied + 1
      end
    end
  end
  out[#out + 1] = string.format("%s: %d replied, %d removed", head, replied, removed)
end

local out = {}
for i = 2, #lines do
  local first, last = lines[i]:match("^thank%s+(%d+)%s+(%d+)")
  if first then thank(tonumber(first), tonumber(last), out) end
end
io.write(table.concat(out, "\n"), "\n")
