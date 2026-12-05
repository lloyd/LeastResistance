local liftlog = require("liftlog")

local function kind(err) return err:match("^([%w_]+):") end

local client = liftlog.connect()
local token, me, ids = nil, 0, {}

local function login(handle, password, out)
  local t, err = client:@@ll_login(«handle, password»)
  if not t then
    if kind(err) ~= "denied" then error(err) end
    token = nil
    out[#out + 1] = handle .. ": login denied"
    return
  end
  token = t
  me = assert(client:@@ll_whoami(«token»))
end

-- The athlete's id, or 0 if no athlete has the handle.
local function athlete(handle)
  if ids[handle] == nil then
    local a, err = client:@@ll_athlete_find(«token, handle»)
    if a then
      ids[handle] = a.id
    elseif kind(err) == "not_found" or kind(err) == "invalid" then
      ids[handle] = 0
    else
      error(err)
    end
  end
  return ids[handle]
end

-- The message for how a call ended: done on success, else the one its
-- failure kind maps to.
local function outcome(ok, err, done, messages)
  if ok then return done end
  local msg = messages[kind(err)]
  if not msg then error(err) end
  return msg
end

local function single(cmd, club, args)
  if cmd == "join" then
    local ok, err = client:@@ll_club_join(«token, club.id»)
    return outcome(ok, err, "joined", { denied = "not invited", conflict = "already a member" })
  end
  if cmd == "leave" then
    local ok, err = client:@@ll_club_leave(«token, club.id»)
    return outcome(ok, err, "left", { not_found = "not a member", conflict = "owner cannot leave" })
  end
  local who = args[1]
  local a = athlete(who)
  if a == 0 then return who .. " unknown" end
  if cmd == "kick" then
    local ok, err = client:@@ll_club_kick(«token, club.id, a»)
    return outcome(ok, err, "removed " .. who, {
      not_found = who .. " not a member", denied = "may not remove " .. who, conflict = who .. " is the owner",
    })
  end
  local ok, err = client:@@ll_club_transfer(«token, club.id, a»)
  return outcome(ok, err, "handed to " .. who, {
    not_found = who .. " not a member", denied = "not the owner", conflict = "already yours",
  })
end

local function invite(club, handles)
  local role, err = client:@@ll_club_role(«token, club.id, me»)
  if not role and kind(err) ~= "not_found" then error(err) end
  if role ~= "owner" and role ~= "admin" then return { "not an admin" } end
  local out = {}
  for _, who in ipairs(handles) do
    local a = athlete(who)
    if a == 0 then
      out[#out + 1] = who .. " unknown"
    else
      local ok, e = client:@@ll_club_invite(«token, club.id, a»)
      out[#out + 1] = outcome(ok, e, "invited " .. who, { conflict = who .. " already in" })
    end
  end
  return out
end

local function staff(club, handles)
  if club.owner ~= me then return { "not the owner" } end
  local roles, cursor = {}, ""
  repeat
    local page = assert(client:@@ll_club_members(«token, club.id, cursor, 50»))
    for _, m in ipairs(page[1]) do roles[m.athlete] = m.role end
    cursor = page[2]
  until cursor == ""
  local out, wanted = {}, {}
  for _, who in ipairs(handles) do
    local a = athlete(who)
    if a == 0 then
      out[#out + 1] = who .. " unknown"
    elseif a == me then
      out[#out + 1] = who .. " is the owner"
    elseif not roles[a] then
      out[#out + 1] = who .. " not a member"
    else
      wanted[a] = true
      if roles[a] == "member" then
        assert(client:@@ll_club_set_role(«token, club.id, a, "admin"»))
        roles[a] = "admin"
        out[#out + 1] = "promoted " .. who
      end
    end
  end
  local drop = {}
  for a, r in pairs(roles) do
    if r == "admin" and not wanted[a] then drop[#drop + 1] = a end
  end
  table.sort(drop)
  local handle_of = {}
  for i = 1, #drop, 50 do
    local batch = table.move(drop, i, math.min(i + 49, #drop), 1, {})
    for _, x in ipairs(assert(client:@@ll_athletes_get_many(«token, batch»))) do handle_of[x.id] = x.handle end
  end
  table.sort(drop, function(x, y) return handle_of[x] < handle_of[y] end)
  for _, a in ipairs(drop) do
    assert(client:@@ll_club_set_role(«token, club.id, a, "member"»))
    roles[a] = "member"
    out[#out + 1] = "demoted " .. handle_of[a]
  end
  local admins = 0
  for _, r in pairs(roles) do
    if r == "admin" then admins = admins + 1 end
  end
  out[#out + 1] = admins .. " admins"
  return out
end

local function run(cmd, name, args, out)
  if not token then
    out[#out + 1] = name .. ": no session"
    return
  end
  local club, err = client:@@ll_club_find(«token, name»)
  if not club then
    if kind(err) ~= "not_found" and kind(err) ~= "invalid" then error(err) end
    out[#out + 1] = name .. ": no such club"
    return
  end
  local lines
  if cmd == "invite" then
    lines = invite(club, args)
  elseif cmd == "staff" then
    lines = staff(club, args)
  else
    lines = { single(cmd, club, args) }
  end
  for _, x in ipairs(lines) do out[#out + 1] = name .. ": " .. x end
end

local out = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if f[1] == "login" then
    login(f[2], f[3], out)
  elseif f[1] then
    run(f[1], f[2], { table.unpack(f, 3) }, out)
  end
end
if #out > 0 then io.write(table.concat(out, "\n"), "\n") end
