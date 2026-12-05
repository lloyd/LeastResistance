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

local function offensive(text, banned)
  for w in text:gmatch("%a+") do
    if banned[w:lower()] then return true end
  end
  return false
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

-- Posts a club comment exactly once; count is how many the club had before.
local function post(club, text, count)
  while true do
    local ok, e = s:call(function(token) return client:@@ll_comment_post(«token, "club", club, text») end)
    if ok then return end
    if kind(e) ~= "retryable" then error(e) end
    -- A lost answer still left the comment behind.
    if assert(s:call(function(token) return client:@@ll_comments_count(«token, "club", club») end)) > count then return end
  end
end

local function moderate(name, banned, out)
  local club, e = s:call(function(token) return client:@@ll_club_find(«token, name») end)
  if not club then
    if kind(e) ~= "not_found" and kind(e) ~= "invalid" then error(e) end
    out[#out + 1] = name .. ": no such club"
    return
  end
  local id = club.id
  local role, r_err = s:call(function(token) return client:@@ll_club_role(«token, id, me») end)
  if not role and kind(r_err) ~= "not_found" then error(r_err) end
  if role ~= "owner" and role ~= "admin" then
    out[#out + 1] = name .. ": not a moderator"
    return
  end
  local comments, cursor = {}, ""
  repeat
    local page = assert(s:call(function(token) return client:@@ll_comments_list(«token, "club", id, cursor, 50») end))
    for _, k in ipairs(page[1]) do comments[#comments + 1] = k end
    cursor = page[2]
  until cursor == ""
  local bad, authors, seen = {}, {}, {}
  for _, k in ipairs(comments) do
    if offensive(k.text, banned) then
      bad[#bad + 1] = k
      if not seen[k.author] then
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
  local strikes, struck = {}, {}
  for _, k in ipairs(bad) do
    assert(s:call(function(token) return client:@@ll_comment_delete(«token, k.id») end))
    out[#out + 1] = string.format("removed %d by %s", k.id, handles[k.author])
    if k.author ~= me then
      if not strikes[k.author] then struck[#struck + 1] = k.author end
      strikes[k.author] = (strikes[k.author] or 0) + 1
    end
  end
  table.sort(struck, function(a, b) return handles[a] < handles[b] end)
  local count, warned, kicked = #comments - #bad, 0, 0
  for _, a in ipairs(struck) do
    local h = handles[a]
    if strikes[a] == 1 then
      post(id, "@" .. h .. " please keep it civil", count)
      count, warned = count + 1, warned + 1
      out[#out + 1] = "warned " .. h
    else
      local ok, k_err = s:call(function(token) return client:@@ll_club_kick(«token, id, a») end)
      if ok then
        kicked = kicked + 1
        out[#out + 1] = "kicked " .. h
      elseif kind(k_err) == "denied" then
        out[#out + 1] = h .. ": may not kick"
      elseif kind(k_err) == "not_found" then
        out[#out + 1] = h .. ": already gone"
      else
        error(k_err)
      end
    end
  end
  if #bad > 0 then post(id, "Moderated: " .. #bad .. " removed", count) end
  out[#out + 1] = string.format("%s: %d removed, %d warned, %d kicked", name, #bad, warned, kicked)
end

local out = {}
for i = 2, #lines do
  local f = {}
  for w in lines[i]:gmatch("%S+") do f[#f + 1] = w end
  if f[1] == "moderate" then
    local banned = {}
    for j = 3, #f do banned[f[j]] = true end
    moderate(f[2], banned, out)
  end
end
io.write(table.concat(out, "\n"), "\n")
