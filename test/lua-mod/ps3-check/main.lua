-- name: PS3 Check
-- description: Runs through what mods can do and writes each result to the log. Host a game with only this mod on and leave the controller alone until it says it is done.

local fields = gCheckFields
local status, results, errors = "starting", 0, 0

local function show(v)
    local t = math.type(v)
    if t == "float" then
        if v ~= v then return "nan" end
        return string.format("%.4f", v)
    elseif type(v) == "string" then return (v:gsub("[^\32-\126]", function(c) return string.format("\\%02x", c:byte()) end))
    elseif type(v) == "table" then local r = {} for i = 1, #v do r[i] = show(v[i]) end return "{" .. table.concat(r, ",") .. "}"
    elseif type(v) == "userdata" then return "userdata" end
    return tostring(v)
end
local function say(name, ...)
    local r = {}
    for i = 1, select("#", ...) do r[i] = show((select(i, ...))) end
    results = results + 1
    print("LT " .. name .. " = " .. table.concat(r, " "))
end
local function check(name, f)
    local r = table.pack(pcall(f))
    if r[1] then say(name, table.unpack(r, 2, r.n)) else errors = errors + 1 say(name, "ERROR " .. tostring(r[2]):sub(1, 160)) end
end
local function sum(s) local h = 5381 for i = 1, #s do h = (h * 33 + s:byte(i)) & 0xFFFFFFFF end return h end

local function language()
    check("lua.format", function() return string.format("%d %5.2f %x %q %g %s", -7, 3.14159, 255, "a\nb", 1e20, true) end)
    check("lua.pack", function() return string.pack("<i4>i2<d<f>I8", -2, 300, 1.5, 0.25, 0x0102030405060708) end)
    check("lua.packnative", function() return string.unpack("i4", string.pack("i4", 123456)) end)
    check("lua.int", function() return 7 // 2, -7 // 2, -7 % 3, 7.5 // 2, 1 << 40, ~0, 0xFFFFFFFFFFFF, math.maxinteger, 3 | 4.0 end)
    check("lua.float", function() return 0.1 + 0.2, 2 ^ 0.5, math.sin(1), math.exp(1), math.floor(-2.5), math.tointeger(3.0), 1 / 0, math.fmod(-7, 3) end)
    check("lua.convert", function() return "10" + 5, 10 .. "", tonumber("0x1F"), tonumber("1e3"), tonumber("z", 36), tostring(1e15), tostring(2^53) end)
    check("lua.string", function() return ("Hello World"):gsub("o", "0"), ("a,b,,c"):find(",,", 1, true), ("key=val"):match("(%w+)=(%w+)"), ("x"):rep(3, "-"), utf8.char(228, 8364), utf8.len("äö") end)
    check("lua.table", function() local t = { 5, 2, 9, 1 } table.sort(t) table.insert(t, 2, 7) table.remove(t, 1) return t, #t, select("#", table.unpack(t)) end)
    check("lua.sort", function() local t = {} for i = 1, 500 do t[i] = i * 7919 % 1009 end table.sort(t, function(a, b) return a > b end) return t[1], t[250], t[500] end)
    check("lua.coroutine", function() local c = coroutine.wrap(function(a) local b = coroutine.yield(a * 2) coroutine.yield(b + 1) end) return c(4), c(10) end)
    check("lua.meta", function() local t = setmetatable({}, { __index = function(_, k) return k .. "!" end, __add = function() return 42 end, __call = function(_, x) return x * 2 end }) return t.hi, t + 1, t(21) end)
    check("lua.closure", function() local n = 0 local function f() n = n + 1 return n end f() f() return f() end)
    check("lua.error", function() local ok, e = pcall(error, { code = 5 }) return ok, e.code end)
    check("lua.gc", function() for i = 1, 20000 do local _ = { i, tostring(i) } end return "ok" end)
    check("lua.deep", function() local function f(n) if n == 0 then return 0 end return 1 + f(n - 1) end return f(150) end)
    local names, count, all = {}, 0, {}
    for k, v in pairs(_G) do if type(v) == "number" and type(k) == "string" then names[#names + 1] = k end end
    table.sort(names)
    for i, k in ipairs(names) do all[#all + 1] = k .. "=" .. show(_G[k]) if i % 50 == 0 or i == #names then say("constants." .. (i + 49) // 50, all[1], sum(table.concat(all, ";"))) all = {} end end
end

local function number_fields(kind, thing, write)
    for _, f in ipairs(fields[kind] or {}) do
        local name, t = f[1], f[2]
        check(kind .. "." .. name, function()
            if not write then return thing[name] end
            local was, r = thing[name], {}
            for _, v in ipairs(t == "i" and { 37, 200, 40000, 305419896, -3 } or t == "n" and { 1.5, -2.25, 100000.5 } or { true, false }) do
                thing[name] = v
                r[#r + 1] = thing[name]
            end
            thing[name] = was
            return r
        end)
    end
end

local id_check = hook_behavior(nil, OBJ_LIST_GENACTOR, true, function(o) o.oFlags = o.oFlags | OBJ_FLAG_UPDATE_GFX_POS_AND_ANGLE o.header.gfx.skipInViewCheck = true end,
    function(o) o.oTimer2 = 0 end, "bhvPs3Check")
define_custom_obj_fields({ oCheckInt = "s32", oCheckUint = "u32", oCheckFloat = "f32" })
local id_count = hook_behavior(nil, OBJ_LIST_DEFAULT, true, function(o) o.oCheckInt = 0 end, function(o) o.oCheckInt = o.oCheckInt + 1 o.oFaceAngleYaw = o.oFaceAngleYaw + 0x100 end, "bhvPs3Count")

local function structs()
    local m = gMarioStates[0]
    check("mario.vec", function() local p = m.pos local x = p.x p.x = 12.5 local r = p.x p.x = x return r, m.faceAngle.y ~= nil, m.vel.y ~= nil end)
    number_fields("MarioState", m, true)
    number_fields("MarioBodyState", m.marioBodyState, true)
    number_fields("Controller", m.controller, true)
    number_fields("Character", m.character, false)
    number_fields("NetworkPlayer", { __index = 0 } and setmetatable({}, { __index = function(_, k) if k == "ping" or k == "lastReceived" or k == "lastSent" or k == "name" then return "-" end return gNetworkPlayers[0][k] end }), false)
    number_fields("ServerSettings", gServerSettings, false)
    number_fields("PlayerPalette", gNetworkPlayers[0].palette, false)
    local o = spawn_non_sync_object(id_check, E_MODEL_GOOMBA, 0, 5000, 0, nil)
    say("object.spawned", o ~= nil)
    if o then
        number_fields("Object", o, true)
        number_fields("GraphNodeObject", o.header.gfx, true)
        number_fields("AnimInfo", o.header.gfx.animInfo, true)
        check("object.custom", function() o.oCheckInt = -5 o.oCheckUint = 4000000000 o.oCheckFloat = 0.75 return o.oCheckInt, o.oCheckUint, o.oCheckFloat end)
        check("object.find", function() return obj_get_first_with_behavior_id(id_check) == o, get_id_from_behavior(o.behavior) == id_check, get_behavior_name_from_id(id_check) end)
        check("object.scale", function() obj_scale(o, 2.5) return o.header.gfx.scale.x end)
        check("object.model", function() obj_set_model_extended(o, E_MODEL_KOOPA_SHELL) return obj_has_model_extended(o, E_MODEL_KOOPA_SHELL) end)
        check("object.badfield", function() return pcall(function() return o.notAField end) end)
        obj_mark_for_deletion(o)
    end
end

local function storage()
    check("storage.save", function() return mod_storage_save("text", "hello there"), mod_storage_save_number("num", 2.5), mod_storage_save_bool("yes", true), mod_storage_save_integer("int", -12345) end)
    check("storage.load", function() return mod_storage_load("text"), mod_storage_load_number("num"), mod_storage_load_bool("yes"), mod_storage_load_integer("int"), mod_storage_load("none") end)
    check("storage.exists", function() mod_storage_remove("text") return mod_storage_exists("text"), mod_storage_exists("num") end)
    check("modfs.write", function()
        local fs = mod_fs_get() or mod_fs_create()
        fs:clear()
        local f = fs:create_file("data.bin", false)
        f:write_integer(-2, INT_TYPE_S8) f:write_integer(0x1234, INT_TYPE_U16) f:write_integer(-70000, INT_TYPE_S32) f:write_integer(1 << 40, INT_TYPE_S64)
        f:write_number(1.25, FLOAT_TYPE_F32) f:write_number(-0.1, FLOAT_TYPE_F64) f:write_bool(true) f:write_string("text") f:write_bytes("\1\2\3")
        f:rewind()
        return f.size, f:read_bytes(f.size)
    end)
    check("modfs.read", function()
        local f = mod_fs_get():get_file("data.bin") f:rewind()
        return f:read_integer(INT_TYPE_S8), f:read_integer(INT_TYPE_U16), f:read_integer(INT_TYPE_S32), f:read_integer(INT_TYPE_S64), f:read_number(FLOAT_TYPE_F32), f:read_number(FLOAT_TYPE_F64), f:read_bool(), f:read_string(), f:read_bytes(3), f:is_eof()
    end)
    check("modfs.text", function() local f = mod_fs_get():create_file("notes.txt", true) f:write_line("one") f:write_line("two") f:rewind() return f:read_line(), f:read_line() end)
    check("modfs.save", function() return mod_fs_get():save(), mod_fs_exists() end)
    check("modfs.reload", function() local fs = mod_fs_reload() return fs.numFiles, fs:get_file("data.bin").size end)
end

local wave_file
local function media()
    check("texture.info", function() local t = get_texture_info("texture_hud_char_mario_head") return t.width, t.height, t.name, t.format, t.size end)
    check("texture.pixels", function()
        local r = {}
        for _, n in ipairs({ "texture_hud_char_mario_head", "texture_hud_char_star", "texture_hud_char_A" }) do
            local t = get_texture_info(n)
            local px, s = texture_to_lua_table(t.texture), {}
            for i, p in ipairs(px) do s[i] = string.char(p.r, p.g, p.b, p.a) end
            r[#r + 1] = #px r[#r + 1] = sum(table.concat(s))
        end
        return r
    end)
    check("texture.made", function()
        local fs = mod_fs_get() or mod_fs_create()
        local f = fs:create_file("made.tex", false)
        f:write_integer(21, INT_TYPE_U8) f:write_integer(4, INT_TYPE_U8) f:write_bytes("made")
        for _, v in ipairs({ 0, 3, 16, 16, 1024 }) do f:write_integer(v, INT_TYPE_U32) end
        for i = 0, 255 do f:write_bytes(string.char(i, 255 - i, 128, 255)) end
        local t = get_texture_info(string.format(MOD_FS_URI_FORMAT, fs.modPath, "made.tex"))
        local p = texture_to_lua_table(t.texture)
        return t.width, t.height, p[11].r, p[11].g, p[11].b, p[11].a
    end)
    check("audio.sample", function() wave_file = audio_sample_load("beep.aiff") audio_sample_play(wave_file, gMarioStates[0].pos, 1) return wave_file.loaded end)
    check("audio.stream", function() local s = audio_stream_load("tune.aiff") audio_stream_set_looping(s, false) audio_stream_play(s, true, 0.5) return s.loaded, audio_stream_get_volume(s), audio_stream_get_looping(s) end)
    check("hud.measure", function() local r = {} for _, f in ipairs({ FONT_NORMAL, FONT_MENU, FONT_HUD, FONT_ALIASED, FONT_SPECIAL }) do djui_hud_set_font(f) r[#r + 1] = djui_hud_measure_text("Hello, PS3 0123") end return r end)
    check("graphics.list", function()
        local r = {}
        for _, n in ipairs({ "mario_butt_dl", "goomba_seg8_dl_0801D760", "coin_seg3_dl_03007800" }) do
            local g = gfx_get_from_name(n)
            r[#r + 1] = g and gfx_get_length(g) or -1
            if g then gfx_parse(g, function(cmd, op) r[#r + 1] = op r[#r + 1] = op == G_VTX and gfx_get_vertex_count(cmd) or 0 end) end
        end
        return r
    end)
    check("graphics.made", function()
        local v = vtx_create("check_vtx", 4)
        for i = 0, 3 do local p = vtx_get_vertex(v, i) p.x = i * 100 p.y = -i * 50 p.z = 7 p.tu = i * 32 p.tv = -i * 32 p.r = 255 - i p.g = i p.b = 9 p.a = 200 end
        local g = gfx_create("check_dl", 4)
        gfx_set_command(g, "gsSPVertex(%v, 4, 0)", v)
        gfx_set_command(gfx_get_command(g, 1), "gsSP2Triangles(0, 1, 2, 0x0, 0, 2, 3, 0x0)")
        gfx_set_command(gfx_get_command(g, 2), "gsSPEndDisplayList()")
        local q = vtx_get_vertex(v, 2)
        return q.x, q.y, q.z, q.tu, q.tv, q.r, q.g, q.b, q.a, gfx_get_vertex_count(g), gfx_get_op(gfx_get_command(g, 1)), gfx_get_op(gfx_get_command(g, 2)), gfx_get_name(g), vtx_get_count(v)
    end)
    check("models", function() return smlua_model_util_get_id("goomba_geo") ~= E_MODEL_ERROR_MODEL, smlua_model_util_get_id("nothing_geo") == E_MODEL_ERROR_MODEL end)
    check("text", function() smlua_text_utils_dialog_replace(DIALOG_000, 1, 4, 30, 200, "Hi\nthere") local d = smlua_text_utils_dialog_get(DIALOG_000) return d.text, d.linesPerBox, smlua_text_utils_course_name_replace(COURSE_BOB, "Check") end)
    check("maths", function() local a, b = { x = 1, y = 2, z = 3 }, { x = 4, y = -5, z = 6 } local c = { x = 0, y = 0, z = 0 } vec3f_cross(c, a, b) return c.x, c.y, c.z, vec3f_dot(a, b), vec3f_length(b), sins(0x2000), coss(0x5555), atan2s(3, 4), approach_s32(5, 20, 4, 3), approach_f32(1, 2, 0.25, 0.25), degrees_to_sm64(90), calculate_yaw(a, b) end)
    check("level.register", function() return level_register("level_nothing_entry", COURSE_NONE, "Check", "chk", 28000, 0x28, 0x28, 0x28) > 0 end)
    check("save", function() return save_file_get_total_star_count(get_current_save_file_num() - 1, COURSE_MIN - 1, COURSE_MAX - 1) >= 0 end)
end

local function world(name)
    local r, water, rays = {}, {}, {}
    for x = -6000, 6000, 1500 do for z = -6000, 6000, 1500 do
        r[#r + 1] = find_floor_height(x, 9000, z)
        water[#water + 1] = find_water_level(x, z)
        if (x + z) % 3000 == 0 then
            local h = collision_find_surface_on_ray(x, 4000, z, 300, -9000, 200)
            rays[#rays + 1] = h.surface and h.hitPos.y or -1.0
            rays[#rays + 1] = h.surface and h.surface.type or -1
            rays[#rays + 1] = h.surface and h.surface.normal.y or 0.0
        end
    end end
    for i = 0, 8 do say(name .. ".floor." .. i, table.move(r, i * 9 + 1, i * 9 + 9, 1, {})) end
    say(name .. ".water", water)
    for i = 0, #rays // 12 do say(name .. ".rays." .. i, table.move(rays, i * 12 + 1, math.min(#rays, i * 12 + 12), 1, {})) end
    local lists = {}
    for l = 0, NUM_OBJ_LISTS - 1 do local n, o = 0, obj_get_first(l) while o do n = n + 1 o = obj_get_next(o) end lists[#lists + 1] = l == OBJ_LIST_PLAYER and "-" or l == OBJ_LIST_UNIMPORTANT and "-" or n end
    say(name .. ".where", gNetworkPlayers[0].currLevelNum, gNetworkPlayers[0].currAreaIndex, gNetworkPlayers[0].currCourseNum, get_level_name(gNetworkPlayers[0].currCourseNum, gNetworkPlayers[0].currLevelNum, 1))
    print("LTinfo " .. name .. " objects " .. show(lists))
end

local hooks, wanted = {}, {}
for k, v in pairs(_G) do if type(k) == "string" and k:sub(1, 5) == "HOOK_" and k ~= "HOOK_MAX" and k ~= "HOOK_UPDATE" and k ~= "HOOK_ON_HUD_RENDER" then wanted[k] = v end end
for k, v in pairs(wanted) do hook_event(v, function() hooks[k] = (hooks[k] or 0) + 1 end) end

gGlobalSyncTable.checkNumber = 0
gPlayerSyncTable[0].checkText = ""
local levels = { { "castle", LEVEL_CASTLE_GROUNDS }, { "bob", LEVEL_BOB }, { "wf", LEVEL_WF }, { "jrb", LEVEL_JRB }, { "ccm", LEVEL_CCM }, { "bbh", LEVEL_BBH }, { "hmc", LEVEL_HMC }, { "lll", LEVEL_LLL }, { "ssl", LEVEL_SSL }, { "ddd", LEVEL_DDD }, { "sl", LEVEL_SL }, { "wdw", LEVEL_WDW }, { "ttm", LEVEL_TTM }, { "thi", LEVEL_THI }, { "ttc", LEVEL_TTC }, { "rr", LEVEL_RR }, { "bowser1", LEVEL_BOWSER_1 }, { "inside", LEVEL_CASTLE } }
local steps, step, wait, counter = {}, 0, 90, nil
local function add(name, pause, f) steps[#steps + 1] = { name, pause, f } end
add("language", 5, language) add("structs", 5, structs) add("storage", 5, storage) add("media", 30, media)
add("sync", 60, function() gGlobalSyncTable.checkNumber = 77 gPlayerSyncTable[0].checkText = "abc" counter = spawn_non_sync_object(id_count, E_MODEL_STAR, 0, 3000, 0, function(o) o.oBehParams = 0x01020304 end) end)
add("synced", 5, function()
    say("sync", gGlobalSyncTable.checkNumber, gPlayerSyncTable[0].checkText)
    check("behavior.loop", function() return counter.oCheckInt > 40, counter.oBehParams, counter.oBehParams2ndByte end)
    check("spawn.many", function() local n = 0 for i = 1, 60 do if spawn_non_sync_object(id_count, E_MODEL_YELLOW_COIN, i * 50, 2000, 0, nil) then n = n + 1 end end return n end)
    check("behavior.vanilla", function() local r = {} for _, b in ipairs({ id_bhvGoomba, id_bhvBobomb, id_bhvKoopa, id_bhvStar, id_bhv1Up }) do r[#r + 1] = spawn_non_sync_object(b, E_MODEL_GOOMBA, 0, 1000, 0, nil) ~= nil end return r end)
    check("sound", function() play_sound(SOUND_MENU_CLICK_FILE_SELECT, gGlobalSoundSource) play_character_sound(gMarioStates[0], CHAR_SOUND_YAHOO) return true end)
    check("action", function() return set_mario_action(gMarioStates[0], ACT_JUMP, 0), gMarioStates[0].action == ACT_JUMP end)
end)
for _, l in ipairs(levels) do
    add("to " .. l[1], 60, function() if gNetworkPlayers[0].currLevelNum ~= l[2] then say(l[1] .. ".warp", warp_to_level(l[2], 1, 1)) end end)
    add(l[1], 5, function() world(l[1]) end)
end
add("hooks", 5, function()
    local n = {} for k in pairs(hooks) do n[#n + 1] = k end table.sort(n)
    print("LTinfo hooks " .. table.concat(n, " "))
    for _, k in ipairs({ "HOOK_MARIO_UPDATE", "HOOK_BEFORE_MARIO_UPDATE", "HOOK_BEFORE_PHYS_STEP", "HOOK_ON_SET_MARIO_ACTION", "HOOK_ON_LEVEL_INIT", "HOOK_ON_WARP", "HOOK_ON_OBJECT_LOAD", "HOOK_ON_OBJECT_UNLOAD", "HOOK_ON_ADD_SURFACE", "HOOK_ON_FIND_FLOOR", "HOOK_ON_PLAY_SOUND", "HOOK_ON_GEO_PROCESS", "HOOK_ON_MODS_LOADED" }) do say(k, hooks[k] ~= nil) end
end)
add("end", 5, function() say("end", results > 900) end)

hook_event(HOOK_UPDATE, function()
    if gNetworkPlayers[0].currAreaSyncValid == false or step > #steps then return end
    gMarioStates[0].health = 0x880
    if wait > 0 then wait = wait - 1 return end
    if step == 0 then say("start", VERSION_NUMBER) end
    step = step + 1
    local s = steps[step]
    if not s then
        status = string.format("done: %d checks, %d errors", results, errors)
        print("LTinfo " .. status)
        djui_chat_message_create("PS3 Check is " .. status)
        return
    end
    status = string.format("%d of %d: %s", step, #steps, s[1])
    local ok, e = pcall(s[3])
    if not ok then errors = errors + 1 say("step." .. s[1]:gsub(" ", "_"), "ERROR " .. tostring(e):sub(1, 200)) end
    wait = s[2]
end)
hook_event(HOOK_ON_HUD_RENDER, function()
    djui_hud_set_resolution(RESOLUTION_N64)
    djui_hud_set_font(FONT_NORMAL)
    djui_hud_set_color(0, 0, 0, 160)
    djui_hud_render_rect(8, 60, 190, 34)
    djui_hud_set_color(255, 255, 255, 255)
    djui_hud_print_text("PS3 Check", 12, 62, 0.4)
    djui_hud_print_text(status, 12, 76, 0.4)
end)
