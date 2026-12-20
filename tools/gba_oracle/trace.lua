-- trace.lua - mGBA 0.10.5 Lua tracer for Sonic Advance (Europe) GBA oracle.
-- Emits compact binary SNTR v1 traces (.gbatrace) matching trace_format.py
-- and tests/trace/pc_trace.c (120 bytes/frame, little-endian, FNV-1a 64-bit).
--
-- Configuration (environment variables or globals set before loading):
--   SNTR_SYMBOLS_JSON : path to tools/gba_oracle/symbols_sa1.json
--   SNTR_INPUTS       : path to .inputs script (start-end:BTN+BTN)
--   SNTR_OUT          : output .gbatrace path
--   SNTR_FRAMES       : number of frames to record (default 600)
--   SNTR_ACT_ID       : optional act_id override (else read gCurrentLevel)
--
-- mGBA Lua API used:
--   callbacks:add("frame", fn)
--   emu:read8 / read16 / read32 / memory.iwram
--   emu:setKeys(bitmask)
--   console:log(msg)

local SYMBOLS_PATH = _G.SNTR_SYMBOLS_JSON or os.getenv("SNTR_SYMBOLS_JSON") or "tools/gba_oracle/symbols_sa1.json"
local INPUTS_PATH  = _G.SNTR_INPUTS       or os.getenv("SNTR_INPUTS")       or "tests/corpus/z1_a1_run_right.inputs"
local OUT_PATH     = _G.SNTR_OUT          or os.getenv("SNTR_OUT")          or "build/traces/gba/z1_a1_run_right.gbatrace"
local MAX_FRAMES   = tonumber(_G.SNTR_FRAMES or os.getenv("SNTR_FRAMES") or "600") or 600
local ACT_OVERRIDE = tonumber(_G.SNTR_ACT_ID or os.getenv("SNTR_ACT_ID") or "")

local SNTR_MAGIC         = "SNTR"
local SNTR_VERSION       = 1
local SNTR_SOURCE_GBA    = "GBA\0"
local SNTR_MAX_OBJ_SLOTS = 8
local SNTR_RECORD_SIZE   = 120
local SNTR_HASH_OFFSET   = 112

local FNV_OFFSET = 0xcbf29ce484222325
local FNV_PRIME  = 0x00000100000001b3

-- GBA KEYINPUT bit positions match canonical SNTR bits 0..9:
--   0=A, 1=B, 2=SELECT, 3=START, 4=RIGHT, 5=LEFT, 6=UP, 7=DOWN, 8=R, 9=L
local BTN_BITS = {
    A      = 1 << 0,
    B      = 1 << 1,
    SELECT = 1 << 2,
    SEL    = 1 << 2,
    START  = 1 << 3,
    RIGHT  = 1 << 4,
    LEFT   = 1 << 5,
    UP     = 1 << 6,
    DOWN   = 1 << 7,
    R      = 1 << 8,
    L      = 1 << 9,
}

local function log_msg(s)
    if console and console.log then
        console:log("[sntr] " .. s)
    else
        print("[sntr] " .. s)
    end
end

local function read_all(path)
    local f = assert(io.open(path, "rb"), "cannot open " .. path)
    local d = f:read("*a")
    f:close()
    return d
end

-- Extract required integer addresses/offsets from symbols_sa1.json without
-- needing an external JSON library.
local function parse_symbols(path)
    local txt = read_all(path)
    local function get_sym_addr(name)
        local pat = '"' .. name .. '"%s*:%s*{.-"address_int"%s*:%s*(%d+)'
        local val = txt:match(pat)
        assert(val, "symbol missing in " .. path .. ": " .. name)
        return tonumber(val)
    end
    local function get_field_off(struct_name, field_name)
        local sstart = txt:find('"' .. struct_name .. '"%s*:%s*{')
        assert(sstart, "struct missing: " .. struct_name)
        local sub = txt:sub(sstart)
        local fpat = '"' .. field_name .. '"%s*:%s*{%s*"offset"%s*:%s*(%d+)'
        local val = sub:match(fpat)
        assert(val, "field missing: " .. struct_name .. "." .. field_name)
        return tonumber(val)
    end
    return {
        gPlayer       = get_sym_addr("gPlayer"),
        gCamera       = get_sym_addr("gCamera"),
        gRingCount    = get_sym_addr("gRingCount"),
        gCourseTime   = get_sym_addr("gCourseTime"),
        gCurrentLevel = get_sym_addr("gCurrentLevel"),
        gStageFlags   = get_sym_addr("gStageFlags"),
        gTasks        = get_sym_addr("gTasks"),
        gBossIndex    = get_sym_addr("gBossIndex"),
        p_qWorldX     = get_field_off("Player", "qWorldX"),
        p_qWorldY     = get_field_off("Player", "qWorldY"),
        p_qSpeedAirX  = get_field_off("Player", "qSpeedAirX"),
        p_qSpeedAirY  = get_field_off("Player", "qSpeedAirY"),
        p_qSpeedGnd   = get_field_off("Player", "qSpeedGround"),
        p_moveState   = get_field_off("Player", "moveState"),
        p_rotation    = get_field_off("Player", "rotation"),
        p_layer       = get_field_off("Player", "layer"),
        c_x           = get_field_off("Camera", "x"),
        c_y           = get_field_off("Camera", "y"),
        t_flags       = get_field_off("Task", "flags"),
        t_priority    = get_field_off("Task", "priority"),
        t_main        = get_field_off("Task", "main"),
    }
end

local function parse_inputs(path)
    local segs = {}
    local act_id = 0
    local f = io.open(path, "r")
    if not f then
        log_msg("warning: inputs file not found: " .. path .. " (using zero inputs)")
        return segs, act_id
    end
    for raw in f:lines() do
        local line = raw:match("^%s*(.-)%s*$")
        if line ~= "" then
            if line:sub(1, 1) == "#" then
                local a = line:match("act=(%d+)")
                if a then act_id = tonumber(a) end
            else
                for tok in line:gmatch("[^,]+") do
                    local rng, btns = tok:match("^%s*([%d%-]+)%s*:%s*(.+)%s*$")
                    if rng and btns then
                        local s, e = rng:match("^(%d+)%-(%d+)$")
                        if not s then
                            s = rng:match("^(%d+)$")
                            e = s and tostring(tonumber(s) + 2) or nil
                        end
                        if s and e then
                            local mask = 0
                            for b in btns:upper():gmatch("[^+%s]+") do
                                if BTN_BITS[b] then
                                    mask = mask | BTN_BITS[b]
                                end
                            end
                            segs[#segs + 1] = { s = tonumber(s), e = tonumber(e), mask = mask }
                        end
                    end
                end
            end
        end
    end
    f:close()
    return segs, act_id
end

local function mask_for_frame(segs, frame)
    local m = 0
    for i = 1, #segs do
        local sg = segs[i]
        if frame >= sg.s and frame <= sg.e then
            m = m | sg.mask
        end
    end
    return m
end

local function fnv1a_64(bytes)
    local h = FNV_OFFSET
    for i = 1, #bytes do
        h = (h ~ bytes:byte(i)) * FNV_PRIME
    end
    return h
end

local function s16(v)
    v = v & 0xFFFF
    if v >= 0x8000 then return v - 0x10000 end
    return v
end

local function s32(v)
    v = v & 0xFFFFFFFF
    if v >= 0x80000000 then return v - 0x100000000 end
    return v
end

local syms = parse_symbols(SYMBOLS_PATH)
local segs, script_act = parse_inputs(INPUTS_PATH)
local act_id = ACT_OVERRIDE or script_act or 0

local out_file = nil
local frame_idx = 0
local records = {}
local finished = false
local cb_id = nil
local SNTR_MOVESTATE_MASK =
    0x00000001 | 0x00000002 | 0x00000004 | 0x00000008 |
    0x00000020 | 0x00000040 | 0x00000080 | 0x00000400 |
    0x00400000 | 0x08000000 | 0x20000000 | 0x40000000

local ct0 = nil

local function flush_and_finish()
    if finished then return end
    finished = true
    out_file = assert(io.open(OUT_PATH, "wb"), "cannot write " .. OUT_PATH)
    local hdr = string.pack(
        "<c4Hc4HIHHI",
        SNTR_MAGIC,
        SNTR_VERSION,
        SNTR_SOURCE_GBA,
        act_id & 0xFFFF,
        #records,
        SNTR_MAX_OBJ_SLOTS,
        SNTR_RECORD_SIZE,
        0
    )
    out_file:write(hdr)
    for i = 1, #records do
        out_file:write(records[i])
    end
    out_file:close()
    log_msg(string.format("wrote %d frames to %s (act_id=%d)", #records, OUT_PATH, act_id))
    if cb_id and callbacks and callbacks.remove then
        callbacks:remove(cb_id)
    end
end

local function sample_tasks()
    local active = 0
    local slots = {}
    for i = 0, 127 do
        local base = syms.gTasks + i * 0x14
        local main_ptr = emu:read32(base + syms.t_main)
        if main_ptr ~= 0 then
            active = active + 1
            if #slots < SNTR_MAX_OBJ_SLOTS then
                local prio = emu:read16(base + syms.t_priority)
                local flgs = emu:read16(base + syms.t_flags)
                slots[#slots + 1] = string.pack("<HhhH", prio, 0, 0, flgs)
            end
        end
    end
    while #slots < SNTR_MAX_OBJ_SLOTS do
        slots[#slots + 1] = string.pack("<HhhH", 0, 0, 0, 0)
    end
    return active, table.concat(slots)
end

local function on_frame()
    if finished then return end
    local mask = mask_for_frame(segs, frame_idx)
    emu:setKeys(mask)

    local px = s32(emu:read32(syms.gPlayer + syms.p_qWorldX))
    local py = s32(emu:read32(syms.gPlayer + syms.p_qWorldY))
    local vx = s16(emu:read16(syms.gPlayer + syms.p_qSpeedAirX))
    local vy = s16(emu:read16(syms.gPlayer + syms.p_qSpeedAirY))
    local gs = s16(emu:read16(syms.gPlayer + syms.p_qSpeedGnd))
    local mv = emu:read32(syms.gPlayer + syms.p_moveState) & SNTR_MOVESTATE_MASK
    local rot = emu:read8(syms.gPlayer + syms.p_rotation) & 0xFF
    local lay = emu:read8(syms.gPlayer + syms.p_layer) & 0xFF

    local cx = s16(emu:read16(syms.gCamera + syms.c_x))
    local cy = s16(emu:read16(syms.gCamera + syms.c_y))
    local rings = emu:read16(syms.gRingCount) & 0xFFFF
    local raw_ct = emu:read32(syms.gCourseTime) & 0xFFFFFFFF
    if ct0 == nil then ct0 = raw_ct end
    local timer = (raw_ct >= ct0) and (raw_ct - ct0) or 0
    local active_cnt, slots_bytes = sample_tasks()

    local boss_hp = 0
    local boss_state = emu:read8(syms.gBossIndex) & 0xFF
    local boss_x = 0
    local boss_y = 0

    local head = string.pack(
        "<IIiihhhBBIhhHIHBBhh",
        frame_idx,
        mask,
        px,
        py,
        vx,
        vy,
        gs,
        lay,
        rot,
        mv,
        cx,
        cy,
        rings,
        timer,
        active_cnt & 0xFFFF,
        boss_hp,
        boss_state,
        boss_x,
        boss_y
    )
    local body = head .. slots_bytes .. string.pack("<H", 0)
    assert(#body == SNTR_HASH_OFFSET, "SNTR body size mismatch: " .. tostring(#body))
    local hash = fnv1a_64(body)
    records[#records + 1] = body .. string.pack("<I8", hash)

    frame_idx = frame_idx + 1
    if frame_idx >= MAX_FRAMES then
        flush_and_finish()
    end
end

log_msg(string.format("armed: rom_syms=%s inputs=%s out=%s frames=%d", SYMBOLS_PATH, INPUTS_PATH, OUT_PATH, MAX_FRAMES))
cb_id = callbacks:add("frame", on_frame)
