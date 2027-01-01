local FL_ONGROUND = 1 
local IN_JUMP = 2    

local bhop_id = on("createmove", function(cmd)
  if not game.ingame() then
    return
  end

  local me = game.local_index()
  if me <= 0 or not ent.valid(me) then
    return
  end
  if input.key_down("space") then
    local flags = ent.flags(me) or 0
    local on_ground = (flags % 2) == FL_ONGROUND
    local has_jump = (math.floor(cmd.buttons / IN_JUMP) % 2) == 1

    if on_ground then
      if not has_jump then
        cmd.buttons = cmd.buttons + IN_JUMP
      end
    else
      if has_jump then
        cmd.buttons = cmd.buttons - IN_JUMP
      end
    end
  end
end)

print("Done")
