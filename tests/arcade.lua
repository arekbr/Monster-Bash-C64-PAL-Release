-- Record single-player input on the Sega G-80 monsterb set.
local machine = manager.machine
local house = assert(tonumber(os.getenv("MB_ARCADE_HOUSE")))
local maze = tonumber(os.getenv("MB_MAZE_ROUND"))
local ram = assert(machine.memory.shares[":mainram"])
local video = assert(machine.memory.shares[":videoram"])
local rom = assert(machine.memory.regions[":maincpu"])
local ports = machine.ioport.ports

local function input(tag, name)
    return assert(ports[tag].fields[name], name)
end

local coin = input(":D7D6", "Coin 1")
local start = input(":D5D4", "1 Player Start")
local fire = input(":D5D4", "P1 Button 1")
local left = input(":D5D4", "P1 Left")
local right = input(":D5D4", "P1 Right")
local phases = {}
for line in io.lines(assert(os.getenv("MB_ARCADE_INPUT"))) do
    local name, frames, mask = line:match("^(%w+),(%d+),(%d+)$")
    assert(name, line)
    phases[#phases + 1] = {name = name, frames = tonumber(frames), mask = tonumber(mask)}
end
assert(#phases > 0)

local trace = assert(io.open(assert(os.getenv("MB_ARCADE_TRACE")), "w"))
trace:write("frame,phase,x,y,lives,score,bonus,candles,shots\n")
local rules = assert(io.open(assert(os.getenv("MB_ARCADE_ROUNDS")), "w"))
for round = 0, 5 do
    rules:write(tostring(rom:read_u8(0x648c + round)), "\n")
end
rules:close()

local function main(address)
    return ram:read_u8(address - 0xc800)
end

local function vr(address)
    return video:read_u8(address - 0xe000)
end

local function set(mask)
    left:set_value((mask & 4) ~= 0 and 1 or 0)
    right:set_value((mask & 8) ~= 0 and 1 or 0)
    fire:set_value((mask & 16) ~= 0 and 1 or 0)
end

local phase, elapsed, frame = 1, 0, 0
local ready
local taps = {}
local cpu = machine.devices[":maincpu"]
local opcodes = cpu.spaces["opcodes"]
-- Use the first scheduler dispatch as frame zero in all three houses.
taps[1] = opcodes:install_read_tap(0x7294, 0x7294, "start_capture", function()
    if not ready and frame > 220 and vr(0xe384) == house then
        ready = frame + 1
    end
end)
if house > 1 then
    local bus = cpu.spaces["program"]
    -- Select the house before the startup table lookup. The scheduler ends the fixture.
    taps[2] = opcodes:install_read_tap(0x72e2, 0x72e2, "choose_house", function()
        if not ready and frame > 200 then
            bus:write_u8(0xe384, house)
            bus:write_u8(0xe385, house)
            if maze then bus:write_u8(0xe380, maze) end
        end
    end)
end
if maze then
    -- $357A is just past the maze rectangles, before the actors can
    -- overwrite the map. Read through the share without a CPU bus cycle.
    local captured = false
    taps[3] = opcodes:install_read_tap(0x357a, 0x357a, "maze_ready", function()
        if captured or frame < 200 or vr(0xe384) ~= 3 then return end
        assert(vr(0xe380) == maze)
        local result = assert(io.open(os.getenv("MB_MAZE_MAP"), "wb"))
        for y = 4, 28 do
            for x = 0, 27 do
                result:write(string.char(vr(0xe000 + x*32 + 31-y)))
            end
        end
        result:close()
        captured = true
    end)
end

local function finish()
    trace:close()
    print("ARCADE_TRACE_COMPLETE")
    machine:exit()
end

emu.register_frame_done(function()
    frame = frame + 1
    if frame == 180 then coin:set_value(1) end
    if frame == 190 then coin:set_value(0) end
    if frame == 210 then start:set_value(1) end
    if frame == 220 then start:set_value(0) end
    -- Keep the tap handles live until the first round of the selected house.
    local first = taps[1] and ready
    if not first or frame < first then return end
    local step = phases[phase]
    if elapsed == 0 then set(step.mask) end
    local player = house == 1 and 0xca50 or 0xca50 + main(0xca50)
    local x = main(player + 6) * 8 + main(player + 8)
    local y = main(player + 7) * 8 + main(player + 9)
    local score = tonumber(string.format("%02x%02x%02x", main(0xc905), main(0xc906), main(0xc907)))
    local shots = 0
    local shot = player + main(player)
    for _ = 1, 3 do
        if (main(shot + 2) & 16) ~= 0 then shots = shots + 1 end
        shot = shot + main(shot)
    end
    local lives = vr(0xe382)
    if frame == first then
        assert(vr(0xe384) == house and main(0xca02) == 0 and lives == 3, "Wrong single-player house")
        assert(main(player + 4) == 0xf8 and main(player + 5) == 0x19, "Wrong player record")
    end
    trace:write(table.concat({frame - first, step.name, x, y, lives, score * 100,
                              vr(0xe38c), vr(0xe393) & 31, shots}, ","), "\n")
    elapsed = elapsed + 1
    if step.name == "survive" and lives == 0 then
        finish()
        return
    end
    if elapsed == step.frames then
        phase, elapsed = phase + 1, 0
        if phase > #phases then
            finish()
        end
    end
end)
