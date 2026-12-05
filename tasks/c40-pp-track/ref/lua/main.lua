local parcelpost = require("parcelpost")

local client = parcelpost.connect()
local out = {}

local function emit(s) out[#out + 1] = s .. "\n" end

for line in io.read("a"):gmatch("[^\n]+") do
  local t = line:match("^%s*(%S+)")
  if t then
    local p, err = client:@@pp_find_tracking(«t»)
    if not p then
      if err:find("^invalid:") then
        emit(t .. " invalid")
      elseif err:find("^not_found:") then
        emit(t .. " unknown")
      else
        error(err)
      end
    else
      local status = assert(client:@@pp_parcel_status(«p»))
      local head = t .. " " .. p .. " " .. status
      if status == "held" then head = head .. " " .. assert(client:@@pp_hold_reason(«p»)) end
      emit(head)
      local n = 0
      while true do
        local page = assert(client:@@pp_history(«p, n, 20»))
        for _, e in ipairs(page) do
          n = n + 1
          emit("  " .. n .. " " .. e[1] .. " " .. e[2])
        end
        if #page < 20 then break end
      end
    end
  end
end
io.write(table.concat(out))
