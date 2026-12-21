-- SPDX-License-Identifier: GPL-3.0-only
-- MAME autoboot script: saves a System 16B or 16A board's RAM (MAME's memory shares) and a snapshot at the frames given,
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
-- S16_INPUTS: a file of lines "<frame> <SERVICE> <P1> <P2>" (hex bytes, active low, as the board reads them): from
-- the end of that frame on, those inputs (tools/inputs.py writes one; build/headless --inputs reads the same file)
local inputs = {}
local path = os.getenv("S16_INPUTS")
if path then
  for line in io.lines(path) do
    local f, a, b, c = string.match(line, "^(%d+)%s+(%x+)%s+(%x+)%s+(%x+)")
    if f then inputs[tonumber(f)] = { SERVICE = tonumber(a, 16), P1 = tonumber(b, 16), P2 = tonumber(c, 16) } end
  end
end
local function apply(values)
  for tag, value in pairs(values) do
    local port = manager.machine.ioport.ports[":" .. tag]
    for _, field in pairs(port.fields) do
      -- (active low: a 0 bit is pressed)
      field:set_value(((value & field.mask) == 0) and 1 or 0)
    end
  end
end
local frame = 0
emu.register_frame_done(function()
  frame = frame + 1
  if frame == 1 then
    -- (the DIP switches MAME ran with: its defaults, for game.cfg's dsw1 and dsw2)
    local f = io.open(out .. "/dsw.txt", "w")
    -- (System 18's are COINAGE and DSW)
    for _, pair in ipairs({ { "DSW1", "dsw1" }, { "DSW2", "dsw2" }, { "COINAGE", "dsw1" }, { "DSW", "dsw2" } }) do
      local port = manager.machine.ioport.ports[":" .. pair[1]]
      if port then f:write(string.format("%s = %02X\n", pair[2], port:read() & 0xFF)) end
    end
    f:close()
  end
  if inputs[frame] then apply(inputs[frame]) end
  if frames[frame] then
    for _, name in ipairs(shares) do
      local s = manager.machine.memory.shares[":" .. name]
      -- (System 16A's work RAM is its "nvram" share)
      if not s and name == "workram" then s = manager.machine.memory.shares[":nvram"] end
      if s then
        local f = io.open(string.format("%s/%s_%06d.bin", out, name, frame), "wb")
        -- (read_u8 follows the share's own byte order, the 68000's: big-endian words)
        for i = 0, s.size - 1 do f:write(string.char(s:read_u8(i))) end
        f:close()
      end
    end
    -- (System 18's VDP: its registers and memories, as big-endian words)
    local vdp = manager.machine.devices[":gen_vdp"]
    if vdp then
      for _, pair in ipairs({ { "0/m_vram", "vdpvram" }, { "0/m_cram", "vdpcram" }, { "0/m_vsram", "vdpvsram" }, { "0/m_regs", "vdpregs" } }) do
        local id = vdp.items[pair[1]]
        if id then
          local item = emu.item(id)
          local f = io.open(string.format("%s/%s_%06d.bin", out, pair[2], frame), "wb")
          for i = 0, item.count - 1 do
            local v = item:read(i)
            f:write(string.char((v >> 8) & 0xFF, v & 0xFF))
          end
          f:close()
        end
      end
    end
    manager.machine.video:snapshot()
  end
  if frame >= last then manager.machine:exit() end
end)
