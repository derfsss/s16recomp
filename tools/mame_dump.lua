-- SPDX-License-Identifier: GPL-3.0-only
-- MAME autoboot script: saves a System 16B board's RAM (MAME's memory shares) and a snapshot at the frames given,
-- then exits. For checking s16recomp against MAME; what it saves is made from the game's data, so keep it out of
-- the repository (ref/ is ignored).
--   S16_OUT=<folder> S16_FRAMES=59,60,299,300 mame <set> -autoboot_script tools/mame_dump.lua -snapshot_directory ...
local out = os.getenv("S16_OUT") or "."
local frames = {}
local last = 0
for n in string.gmatch(os.getenv("S16_FRAMES") or "600", "%d+") do
  frames[tonumber(n)] = true
  if tonumber(n) > last then last = tonumber(n) end
end
local shares = { "tileram", "textram", "sprites", "paletteram", "workram" }
local frame = 0
emu.register_frame_done(function()
  frame = frame + 1
  if frames[frame] then
    for _, name in ipairs(shares) do
      local s = manager.machine.memory.shares[":" .. name]
      if s then
        local f = io.open(string.format("%s/%s_%06d.bin", out, name, frame), "wb")
        -- (read_u8 follows the share's own byte order, the 68000's: big-endian words)
        for i = 0, s.size - 1 do f:write(string.char(s:read_u8(i))) end
        f:close()
      end
    end
    manager.machine.video:snapshot()
  end
  if frame >= last then manager.machine:exit() end
end)
