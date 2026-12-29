--!strict
-- skateboard_melee_test.luau  (build 14, 2026-12-29)
-- In-game TEST for "the skateboard as a melee weapon". Not the real feature.
--
-- What it checks, all written to vise.log with the prefix "skateboard_test:":
--   1. VISE's weapon copy: a copy of the game's Baseball Bat named "Skateboard"
--      (vise.weapon.register from weaponspec_melee_bat_default) with its own skateboard icon
--      (mods\textures\weaponspec_melee_skateboard.dgtex, texture weaponspec_melee_skateboard_50732).
--   2. The bat's own model can be hidden while it is in her hands (ENTITY::SET_ENTITY_VISIBLE).
--   3. The skate mod's board model (mint_skateboards_dsp_01a) sits in her right hand, held
--      by its front truck (a mallgrab): it hangs down along her leg at rest and lines up with
--      the hidden bat in a swing. The grip is measured from her hand in the game.
--   5. Hits: whoever she targets, and the nearest car, are watched while she holds it; every
--      drop in their health is logged.
--   6. On the ground: a dropped copy shows the board instead of the bat. It is still the game's own
--      weapon pickup, so it is picked up like any weapon.
--   7. A marker on the minimap and map (scripts\skateboard\marker.png) for every board that lies loose:
--      dropped as a weapon, or left behind by the skate mod.
--   8. The weapon picture at the top left of the screen: the wheel's icon (scripts\skateboard\icon.png).
--   9. A dropped copy becomes the skate mod's own board (vise-skate chain50 or newer): it rolls and can be
--      ridden. "Skateboard as weapon" in the MODS tab of the wheel (the skate mod's row) puts it in her hands to fight.
--  10. With vise-skate chain58 or newer the copy stays in her inventory, and in the wheel, while the skate mod has the
--      board: pick it in the melee slot and the board in her hand becomes the weapon. No key works in a menu or a shop.
--  11. The board lies on the ground (vise-skate chain59 or newer): the game's pickup button (L1; a tap, held is still the
--      wheel) picks it up as the weapon, with a prompt of its own. Triangle stays the skate mod's kick-up.
--
-- Key: NUMPAD 7 gives and draws the copy; NUMPAD 7 again takes it away (out of the inventory).
-- The copy is also taken away when this script unloads. It talks to the skate mod only
-- through VISE's events.
-- To remove the test: delete this one file.
--
-- Reads only, never clears: damage records are read, not cleared, so Agii's Euphoria still sees
-- every hit.

local TAG = "skateboard_test: "
local KEY = "NUMPAD7"

local SPEC = "weaponspec_melee_skateboard" -- weapon hash = spec hash (same key, as in VISE's test mod)
local TEMPLATE = "weaponspec_melee_bat_default" -- the game's Baseball Bat (0x29E48687)
local LABEL = "Skateboard"
local ICON = "weaponspec_melee_skateboard_50732" -- name printed by VISE's stream_texture.py add (it added _50732)

local BOARD_MODEL = "mint_skateboards_dsp_01a" -- the skate mod's board (its vise-vfs model)
local HAND = 22798 -- SKEL_R_Hand (the skate mod's right hand bone)
-- Her closed fist in the hand bone's frame: the palm bone sits 0.075 m along x, the palm faces -z
-- (vise-skate board.cpp kPalmInHand, hold_core.hpp kPalmSkin).
local PALM = { 0.075, 0.0, -0.02 }
-- The front truck's hanger in the board model (x across, y deck up, z towards the nose; board.cpp kGripModel).
local TRUCK = { -0.0222, -0.085, 0.2483 }

local SOLD = vise.joaat("SOLD") -- removal reason that takes a weapon out of the inventory (VendreArmes, measured 12-23)

local function log(s: string)
    vise.log(TAG .. s)
end

local function call(name: string, sig: string, ...: any): (boolean, any, any, any)
    if not vise.native.available() then
        return false
    end
    return pcall(vise.native.call, name, sig, ...)
end

local function valid(h: any): boolean
    return type(h) == "string" and vise.native.handle_valid(h)
end

local function hex(v: any): string
    if type(v) ~= "number" then
        return tostring(v)
    end
    return string.format("0x%08X", v)
end

local function player(): string?
    local ok, ped = call("PLAYER::PLAYER_PED_ID", "->h")
    if ok and valid(ped) then
        return ped
    end
    return nil
end

local function in_world(ped: string): boolean
    local ok, x, y, z = call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", ped, true)
    if not ok or type(x) ~= "number" or (math.abs(x) < 0.01 and math.abs(y) < 0.01 and math.abs(z) < 0.01) then
        return false
    end
    local okf, faded = call("CAMERA::IS_SCREEN_FADED_OUT", "->b")
    return not (okf and faded == true)
end

---------------------------------------------------------------------------------------------------
-- 1. the copy
local reg: any = nil
local attempts = 0
local retry = 0.0
local world_s = 0.0

local function try_register()
    local api = (vise :: any).weapon
    if type(api) ~= "table" or type(api.register) ~= "function" then
        if attempts == 0 then
            log("vise.weapon.register is missing in this VISE: test stops")
        end
        attempts = 99
        return
    end
    local okr, ready = pcall(api.can_register)
    if not okr or ready ~= true then
        return
    end
    attempts += 1
    local ran, ok, info = pcall(api.register, {
        name = SPEC,
        spec = SPEC,
        template = TEMPLATE,
        label = LABEL,
        icon = ICON,
        template_icon = TEMPLATE, -- the bat's picture key, swapped for ours
        droppable = true,
    })
    if ran and ok == true and type(info) == "table" then
        reg = info
        log(string.format("1. copy registered: %s weapon %s spec %s from %s / %s, icon %s swapped %s",
            LABEL, hex(info.weapon_hash), hex(info.spec_hash), hex(info.template_weapon_hash), hex(info.template_spec_hash),
            tostring(info.icon_key), tostring(info.icon_swapped)))
        log("press NUMPAD 7 to get it")
        pcall(vise.events.emit, "skate.weapon", { held = false }) -- the skate mod shows its wheel row once it has heard this
    elseif attempts == 1 or attempts == 10 or attempts == 30 then
        log(string.format("register try %d refused: %s", attempts, tostring(if ran then info else ok)))
    end
end

local function weapon_hash(): number
    return if reg then (reg.weapon_hash :: number) else 0
end

local function current_weapon(ped: string): number
    local out = buffer.create(16)
    local ok, armed = call("WEAPON::GET_CURRENT_PED_WEAPON", "h,buf,i32,b->b", ped, out, 0, false)
    if ok and armed == true then
        return buffer.readu32(out, 0)
    end
    return 0
end

local function has_it(ped: string): boolean
    local ok, yes = call("WEAPON::HAS_PED_GOT_WEAPON", "h,u32,i32,b->b", ped, weapon_hash(), 0, false)
    return ok and yes == true
end

-- give -> equip -> held ; remove
local want = "none" -- "give", "equip", "remove", "none"
local want_s = 0.0
local guid: buffer? = nil
local lost_at_once = false -- it just left her inventory
local had = false -- she had the copy at the last look (a loss we did not cause = dropped)

local function give(ped: string)
    local ok, r = call("VISE::_GIVE_ITEM_TO_PED", "h,u32,i32->i32", ped, reg.item_hash or reg.spec_hash, 1)
    log("1. give -> " .. tostring(if ok then r else "call failed"))
    want, want_s = "equip", 0.0
end

local function equip(ped: string, dt: number)
    want_s += dt
    if has_it(ped) then
        call("WEAPON::SET_CURRENT_PED_WEAPON", "h,u32,b,i32,b,b,i32->", ped, weapon_hash(), true, 0, false, false, 0)
        if current_weapon(ped) == weapon_hash() then
            local g = buffer.create(16)
            local okg, got = call("WEAPON::_GET_CURRENT_PED_WEAPON_GUID", "h,buf->b", ped, g)
            guid = if okg and got == true then g else nil
            log(string.format("1. OK: she holds the copy after %.1f s (guid read %s)", want_s, tostring(guid ~= nil)))
            want = "none"
            return
        end
    end
    if want_s > 8.0 then
        log(string.format("1. FAILED: not in her hands after 8 s (has it %s, current %s)", tostring(has_it(ped)), hex(current_weapon(ped))))
        want = "none"
    end
end

local function remove(ped: string, dt: number, first: boolean)
    if first then
        want_s = 0.0
        if guid == nil and current_weapon(ped) == weapon_hash() then
            local g = buffer.create(16)
            local okg, got = call("WEAPON::_GET_CURRENT_PED_WEAPON_GUID", "h,buf->b", ped, g)
            guid = if okg and got == true then g else nil
        end
        if guid == nil then
            log("remove: no inventory id read (draw it once, then press NUMPAD 7 again)")
            want = "none"
            return
        end
        local ok, r = call("WEAPON::_REMOVE_WEAPON_FROM_PED_BY_GUID", "h,buf,u32->i32", ped, guid, SOLD)
        log("remove -> " .. tostring(if ok then r else "call failed"))
    end
    want_s += dt
    if not has_it(ped) then
        log(string.format("removed from the inventory after %.1f s", want_s))
        guid = nil
        had = false
        want = "none"
    elseif want_s > 4.0 then
        log("remove: still in the inventory after 4 s")
        want = "none"
    end
end

---------------------------------------------------------------------------------------------------
-- 2. + 3. hide the bat, board on it
local bat: string? = nil -- weapon object we hid
local board: string? = nil
type Slot = { req: number, asked: number } -- VISE tracked-spawn request id, seconds since it was asked for
local hand_slot: Slot = { req = 0, asked = 0.0 }
local model_wait = -1.0 -- seconds the board model has been loading (-1: not asked)
local board_failed = false
local looked = false
local share, pinned_share = 0.0, -1.0 -- share of the rest direction in the grip: now, and in the last pin

local function weapon_object(ped: string): string?
    local ok, h = call("WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX", "h,i32->h", ped, 0)
    if ok and valid(h) then
        local oke, e = call("ENTITY::DOES_ENTITY_EXIST", "h->b", h)
        if oke and e == true then
            return h
        end
    end
    return nil
end

local function visible(h: string): string
    local ok, v = call("ENTITY::IS_ENTITY_VISIBLE", "h->b", h)
    return if ok then tostring(v) else "?"
end

-- hiding the bat also hides whatever is attached to it, so the board is shown again whenever that happened
local function keep_visible(h: string)
    local ok, v = call("ENTITY::IS_ENTITY_VISIBLE", "h->b", h)
    if ok and v ~= true then
        call("ENTITY::SET_ENTITY_VISIBLE", "h,b->", h, true)
    end
end

local function delete_board()
    if board ~= nil then
        call("ENTITY::DETACH_ENTITY", "h,b,b->", board, false, false)
        call("OBJECT::DELETE_OBJECT", "buf->", buffer.fromstring(board))
        log("board model deleted")
    end
    if hand_slot.req ~= 0 then
        call("VISE::_CREATE_RELEASE", "u32->b", hand_slot.req)
    end
    board, hand_slot.req = nil, 0
    share, pinned_share = 0.0, -1.0
end

-- the board model as an object, made at `obj`; nil until it is there
local function spawn_board(slot: Slot, obj: string, dt: number): string?
    if board_failed then
        return nil
    end
    local key = vise.mm3_64(BOARD_MODEL)
    local okl, loaded = call("STREAMING::HAS_MODEL_LOADED", "u64->b", key)
    if not (okl and loaded == true) then
        if model_wait < 0 then
            local okv, isv = call("STREAMING::IS_MODEL_VALID", "u64->b", key)
            if not (okv and isv == true) then
                log("3. board model " .. BOARD_MODEL .. " unknown to the game (skate mod's files missing?): no board")
                board_failed = true
                return nil
            end
            call("STREAMING::REQUEST_MODEL", "u64->", key)
            model_wait = 0.0
        end
        model_wait += dt
        if model_wait > 10.0 then
            log("3. board model not loaded after 10 s: no board")
            board_failed = true
        end
        return nil
    end
    if slot.req == 0 then
        local okp, x, y, z = call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", obj, true)
        if not okp or type(x) ~= "number" then
            return nil
        end
        -- a tracked spawn hands back OUR object, so the skate mod's own board (same model) is never taken
        local okc, q = call("VISE::_CREATE_OBJECT_TRACKED", "u64,v3,b->u32", key, x, y, z, false)
        if not okc or type(q) ~= "number" or q == 0 then
            log("3. board spawn refused (" .. tostring(if okc then q else "no tracked spawn in this VISE") .. "): no board")
            board_failed = true
            return nil
        end
        slot.req, slot.asked = q, 0.0
        log("3. board asked for (request " .. tostring(q) .. ")")
        return nil
    end
    slot.asked += dt
    local okr, state, h = call("VISE::_CREATE_RESULT", "u32->i32,h", slot.req)
    if okr and state == 2 and valid(h) then
        call("VISE::_CREATE_RELEASE", "u32->b", slot.req)
        slot.req = 0
        call("ENTITY::SET_ENTITY_COLLISION", "h,b,b,b->", h, false, false, false)
        log("3. board object " .. h .. " made")
        return h
    elseif (okr and (state == 3 or state == 0)) or slot.asked > 6.0 then
        call("VISE::_CREATE_RELEASE", "u32->b", slot.req)
        slot.req = 0
        log("3. board spawn " .. (if okr and state == 3 then "failed" elseif okr and state == 0 then "lost" else "timed out") .. ": no board")
        board_failed = true
    end
    return nil
end

---------------------------------------------------------------------------------------------------
-- the grip: front truck in her right fist. Two board directions, both with the truck at her palm:
--   rest  = hanging straight down beside her leg, measured once while she stands still
--   swing = along the hidden bat, so a swing looks the way the bat swings
-- The board is fixed to her hand bone; how far the bat has left its resting direction picks the mix.
type V = { number }
type M = { V } -- three columns: where the board's (or bone's) x, y and z point

local function dot(a: V, b: V): number
    return a[1] * b[1] + a[2] * b[2] + a[3] * b[3]
end
local function sub(a: V, b: V): V
    return { a[1] - b[1], a[2] - b[2], a[3] - b[3] }
end
local function mul(a: V, k: number): V
    return { a[1] * k, a[2] * k, a[3] * k }
end
local function len(a: V): number
    return math.sqrt(dot(a, a))
end
local function unit(a: V): V
    return mul(a, 1 / math.max(len(a), 1e-6))
end
local function cross(a: V, b: V): V
    return { a[2] * b[3] - a[3] * b[2], a[3] * b[1] - a[1] * b[3], a[1] * b[2] - a[2] * b[1] }
end
local function angle(a: V, b: V): number
    return math.deg(math.acos(math.clamp(dot(unit(a), unit(b)), -1, 1)))
end
local function into(m: M, v: V): V -- world direction -> m's own axes
    return { dot(m[1], v), dot(m[2], v), dot(m[3], v) }
end
local function out(m: M, v: V): V
    local r = { 0, 0, 0 }
    for k = 1, 3 do
        r[k] = m[1][k] * v[1] + m[2][k] * v[2] + m[3][k] * v[3]
    end
    return r
end

local function vec(ok: boolean, x: any, y: any, z: any): V?
    if ok and type(x) == "number" and type(y) == "number" and type(z) == "number" and x == x and y == y and z == z then
        return { x, y, z }
    end
    return nil
end
local function bone_at(ped: string, x: number, y: number, z: number): V?
    return vec(call("PED::GET_PED_BONE_COORDS", "h,i32,v3->v3", ped, HAND, x, y, z))
end
local function entity_at(e: string, x: number, y: number, z: number): V?
    return vec(call("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS", "h,v3->v3", e, x, y, z))
end
-- origin, axes (unit) and size of a frame, from its origin and a point on each axis
local function frame(at: (number, number, number) -> V?): (V?, M, number)
    local o, x, y, z = at(0, 0, 0), at(0.5, 0, 0), at(0, 0.5, 0), at(0, 0, 0.5)
    if o == nil or x == nil or y == nil or z == nil then
        return nil, {}, 1
    end
    local ax, ay, az = mul(sub(x, o), 2), mul(sub(y, o), 2), mul(sub(z, o), 2)
    local size = len(ax)
    if math.abs(size - 1) > 0.2 or math.abs(dot(unit(ax), unit(ay))) > 0.1 or dot(cross(ax, ay), az) < 0.5 then
        return nil, {}, 1
    end
    local ux = unit(ax)
    local uy = unit(sub(ay, mul(ux, dot(ay, ux))))
    return o, { ux, uy, cross(ux, uy) }, size
end

local function to_quat(m: M): V
    local tr = m[1][1] + m[2][2] + m[3][3]
    if tr > 0 then
        local s = math.sqrt(tr + 1) * 2
        return { (m[2][3] - m[3][2]) / s, (m[3][1] - m[1][3]) / s, (m[1][2] - m[2][1]) / s, 0.25 * s }
    end
    local i = if m[1][1] > m[2][2] then (if m[1][1] > m[3][3] then 1 else 3) else (if m[2][2] > m[3][3] then 2 else 3)
    local j = i % 3 + 1
    local k = j % 3 + 1
    local s = math.sqrt(math.max(1e-9, 1 + m[i][i] - m[j][j] - m[k][k])) * 2
    local q = { 0, 0, 0, (m[j][k] - m[k][j]) / s }
    q[i], q[j], q[k] = 0.25 * s, (m[i][j] + m[j][i]) / s, (m[i][k] + m[k][i]) / s
    return q
end
local function mix(a: V, b: V, w: number): M -- the shorter way round, w = share of b
    local d = a[1] * b[1] + a[2] * b[2] + a[3] * b[3] + a[4] * b[4]
    local s = if d < 0 then -1 else 1
    local q = {}
    local n = 0
    for k = 1, 4 do
        q[k] = a[k] * (1 - w) + b[k] * w * s
        n += q[k] * q[k]
    end
    n = math.sqrt(math.max(n, 1e-9))
    local x, y, z, r = q[1] / n, q[2] / n, q[3] / n, q[4] / n
    return {
        { 1 - 2 * (y * y + z * z), 2 * (x * y + z * r), 2 * (x * z - y * r) },
        { 2 * (x * y - z * r), 1 - 2 * (x * x + z * z), 2 * (y * z + x * r) },
        { 2 * (x * z + y * r), 2 * (y * z - x * r), 1 - 2 * (x * x + y * y) },
    }
end
-- attach angles (radians, order 2: Rz * Rx * Ry), as the skate mod's own board.cpp euler_yxz
local function angles(m: M): (number, number, number)
    local sx = math.clamp(m[2][3], -1, 1)
    if math.abs(sx) < 0.9999 then
        return math.asin(sx), math.atan2(-m[1][3], m[3][3]), math.atan2(-m[2][1], m[2][2])
    end
    return math.asin(sx), 0, math.atan2(m[1][2], m[1][1])
end

local swing_q: V? = nil -- board in the hand's axes, along the bat
local rest_q: V? = nil -- the same, hanging down
local rest_tip: V? = nil -- the bat's direction at rest, in her own forward / left / up
local tip_sign = 0 -- which way along its z the bat's far end lies (0: not measured)
local still_s, wait_s, check_s = 0.0, 0.0, -1.0
local still_tip: V? = nil
local still_hand: V? = nil
local hand_size = 1.0

local function measure_tip(obj: string, palm: V, at: V, axes: M)
    local grip_z = dot(sub(palm, at), axes[3])
    local lo, hi = buffer.create(32), buffer.create(32)
    local okm, model = call("ENTITY::GET_ENTITY_MODEL", "h->u64", obj)
    local okd = okm and call("MISC::GET_MODEL_DIMENSIONS", "u64,buf,buf->", model, lo, hi)
    local a, b = buffer.readf32(lo, 8), buffer.readf32(hi, 8)
    if okd and math.abs(b - a) > 0.3 and math.abs(b - a) < 3 then
        tip_sign = if math.abs(b - grip_z) >= math.abs(a - grip_z) then 1 else -1
        log(string.format("4. bat runs from %.3f to %.3f m, her palm at %.3f: far end is %sz", a, b, grip_z, if tip_sign > 0 then "+" else "-"))
    else
        tip_sign = 1
        log(string.format("4. bat's length not readable, far end taken as +z (her palm at %.3f)", grip_z))
    end
end

-- true once the board is on her hand
local function pin(ped: string, w: number): boolean
    local okb, bone = call("PED::GET_PED_BONE_INDEX", "h,i32->i32", ped, HAND)
    if swing_q == nil or not okb or type(bone) ~= "number" or bone < 0 then
        return false
    end
    local m = if rest_q ~= nil then mix(swing_q, rest_q, w) else mix(swing_q, swing_q, 0)
    local off = sub(PALM, mul(out(m, TRUCK), 1 / hand_size))
    local rx, ry, rz = angles(m)
    call("ENTITY::ATTACH_ENTITY_TO_ENTITY", "h,h,i32,v3,v3,b,b,b,b,i32->", board, ped, bone,
        off[1], off[2], off[3], rx, ry, rz, false, false, false, false, 2)
    pinned_share = w
    return true
end

local function grip_tick(ped: string, obj: string, dt: number)
    local hand, h, size = frame(function(x, y, z)
        return bone_at(ped, x, y, z)
    end)
    local at, b = frame(function(x, y, z)
        return entity_at(obj, x, y, z)
    end)
    local me, body = frame(function(x, y, z)
        return entity_at(ped, x, y, z)
    end)
    if hand == nil or at == nil or me == nil then
        wait_s += dt
        if wait_s > 5 then
            wait_s = -1e9
            log("4. her hand, the bat or her body can't be measured: hand " .. tostring(hand ~= nil) .. ", bat " .. tostring(at ~= nil) .. ", body " .. tostring(me ~= nil))
        end
        return
    end
    hand_size = size
    local palm = bone_at(ped, PALM[1], PALM[2], PALM[3]) or hand
    if tip_sign == 0 then
        measure_tip(obj, palm, at, b)
    end
    local tip = mul(b[3], tip_sign)
    local up = { 0, 0, 1 }
    local ahead = unit({ body[2][1], body[2][2], 0 })
    local left = cross(up, ahead)
    local tip_her = { dot(tip, ahead), dot(tip, left), tip[3] }

    if rest_q == nil then
        -- along the bat, tail to its far end, deck facing as the bat model's own +y (as in build 2)
        local z = mul(tip, -1)
        local along: M = { into(h, cross(b[2], z)), into(h, b[2]), into(h, z) }
        swing_q = to_quat(along)
        -- hanging: only while she stands still with the bat pointing down
        local okv, speed = call("ENTITY::GET_ENTITY_SPEED", "h->f32", ped)
        local calm = okv and type(speed) == "number" and speed < 0.15 and tip[3] < -0.35
        if calm and still_tip ~= nil and still_hand ~= nil and angle(tip, still_tip) < 4 and angle(h[1], still_hand) < 4 then
            still_s += dt
        else
            still_s, still_tip, still_hand = 0.0, tip, h[1]
        end
        wait_s += dt
        if wait_s > 15 then
            wait_s = -1e9
            log(string.format("4. no rest pose yet: speed %s, bat points forward %.2f left %.2f up %.2f", tostring(speed), tip_her[1], tip_her[2], tip_her[3]))
        end
        if still_s >= 0.6 then
            -- board x forward, deck (grip tape) towards her leg, nose up: the skate mod's side carry
            local hang: M = { into(h, ahead), into(h, left), into(h, up) }
            rest_q, rest_tip = to_quat(hang), tip_her
            log(string.format("4. rest pose measured: bat points forward %.2f left %.2f up %.2f; her fist is %.0f degrees off the truck's axle; board turned %.0f degrees from the bat",
                tip_her[1], tip_her[2], tip_her[3], angle(h[2], ahead), 180 - angle(tip, up)))
            check_s = 0.0
        end
    end

    local goal = 0.0
    if rest_tip ~= nil then
        local t = math.clamp((75 - angle(tip_her, rest_tip)) / 35, 0, 1) -- up to 40 degrees off: rest; from 75: swing
        goal = t * t * (3 - 2 * t)
    end
    share += (goal - share) * math.min(1, dt / 0.08)
    if math.abs(share - goal) < 0.01 then
        share = goal
    end

    local oka, on = call("ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY", "h,h->b", board, ped)
    local loose = not (oka and on == true)
    if loose or math.abs(share - pinned_share) > 0.02 or (share == goal and share ~= pinned_share) or rest_q == nil then
        local done = pin(ped, share)
        if loose then
            log("3. board pinned to her right hand: " .. tostring(done))
        end
    end

    -- one reading back once it hangs: is the truck really in her palm, does the board really hang down
    if check_s >= 0 and share >= 1 then
        check_s += dt
        local truck = entity_at(board :: string, TRUCK[1], TRUCK[2], TRUCK[3])
        local zero, nose = entity_at(board :: string, 0, 0, 0), entity_at(board :: string, 0, 0, -1)
        if check_s > 0.7 and truck ~= nil and zero ~= nil and nose ~= nil then
            check_s = -1.0
            log(string.format("4. GRIP CHECK: truck to palm %.1f cm (want under 3), board %.0f degrees off straight down (want under 15)",
                100 * len(sub(truck, palm)), angle(sub(nose, zero), { 0, 0, -1 })))
        end
    end
end

---------------------------------------------------------------------------------------------------
-- on the ground: a dropped copy is the game's own pickup with the bat's model. The pickup stays (prompt,
-- physics, picking it up as the weapon); its bat is hidden and the board stands on its wheels in its place.
type Ground = { obj: string, slot: Slot, board: string?, at: V?, up: V?, still: number, told: boolean, age: number,
    fresh: boolean, guid: buffer?, offered: boolean?, late: boolean? } -- fresh: dropped just now, so the skate mod may take it over
local ground: { Ground } = {}
local bat_model: any = nil -- model key of the hidden bat, read while she holds it
local says_ours = false -- the game names her bat object as our copy, so a real bat is never mistaken for it
local bat_mid, bat_thick = 0.4, 0.035 -- the bat's middle along its z, and half its thickness (measured below)
local last_bat: string? = nil
local last_guid: buffer? = nil -- its inventory id, kept for when it lies on the ground
local spent: { [string]: boolean } = {} -- pickups handed to the skate mod
local dropped_s, scan_s = -1.0, 0.0
local given_s = 9.0 -- since the copy was last given: the game makes its object a moment before it is in her hand
local WHEELS = 0.1257 -- board model origin above the wheels' lowest point (board.cpp kOriginAboveContact)
local MIDDLE: V = { -0.0222, 0.0, -0.0017 } -- the deck's middle in the board model (kDeckCentre, x and z)

local function exists(h: string): boolean
    local ok, e = call("ENTITY::DOES_ENTITY_EXIST", "h->b", h)
    return ok and e == true
end

local function weapon_type(h: string): number
    local ok, w = call("WEAPON::_GET_WEAPON_TYPE_FROM_OBJECT", "h->i32", h)
    return if ok and type(w) == "number" then w % 4294967296 else 0
end

local function known(h: string): boolean
    if spent[h] then
        return true
    end
    for _, g in ground do
        if g.obj == h then
            return true
        end
    end
    return false
end

local function attached(h: string): boolean
    local ok, on = call("ENTITY::IS_ENTITY_ATTACHED", "h->b", h)
    return ok and on == true
end

local function remember_bat(obj: string)
    if bat_model ~= nil then
        return
    end
    local okm, model = call("ENTITY::GET_ENTITY_MODEL", "h->u64", obj)
    if not okm or model == nil then
        return
    end
    bat_model = model
    says_ours = weapon_type(obj) == weapon_hash()
    local lo, hi = buffer.create(32), buffer.create(32)
    if call("MISC::GET_MODEL_DIMENSIONS", "u64,buf,buf->", model, lo, hi) then
        local a, b = buffer.readf32(lo, 8), buffer.readf32(hi, 8)
        local thick = (buffer.readf32(hi, 0) - buffer.readf32(lo, 0)) / 2
        if b - a > 0.3 and b - a < 3 and thick > 0.005 and thick < 0.2 then
            bat_mid, bat_thick = (a + b) / 2, thick
        end
    end
    log(string.format("6. bat model %s, middle %.3f, half thickness %.3f, its object says weapon %s (ours %s)",
        tostring(model), bat_mid, bat_thick, hex(weapon_type(obj)), hex(weapon_hash())))
end

-- the nearest loose bat object that is a copy of ours; just_dropped also takes one the game still calls a bat
local function find_dropped(ped: string, just_dropped: boolean): string?
    local list: { string } = {}
    if just_dropped and last_bat ~= nil then
        table.insert(list, last_bat)
    end
    local ok, x, y, z = call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", ped, true)
    if ok and bat_model ~= nil and type(x) == "number" then
        for _, mission in { false, true } do
            local okc, h = call("OBJECT::GET_CLOSEST_OBJECT_OF_TYPE", "v3,f32,u64,u64,b->h", x, y, z, if just_dropped then 5.0 else 25.0, bat_model, 0, mission)
            if okc and valid(h) then
                table.insert(list, h)
            end
        end
    end
    for _, h in list do
        if exists(h) and not known(h) and not attached(h) then
            local w = weapon_type(h)
            if w == weapon_hash() or (just_dropped and not says_ours and (w == 0 or w == reg.template_weapon_hash)) then
                log(string.format("6. dropped copy found: weapon %s%s", hex(w), if h == last_bat then " (the same object she held)" else ""))
                return h
            end
        end
    end
    return nil
end

-- stand the board on its wheels where the bat lies, along the bat
local function settle(g: Ground, dt: number)
    local mine = g.board :: string
    local at, b = frame(function(x, y, z)
        return entity_at(g.obj, x, y, z)
    end)
    if at == nil then
        return
    end
    local nose, up = b[3], { 0, 0, 1 }
    local flat = sub(up, mul(nose, dot(up, nose)))
    up = if len(flat) > 0.3 then unit(flat) else b[2] -- bat on its end: keep to the bat's own side
    local okc, on = call("ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY", "h,h->b", mine, g.obj)
    local loose = not (okc and on == true)
    if loose or g.up == nil or angle(into(b, up), g.up) > 1.5 then
        local board_axes: M = { cross(up, nose), up, nose }
        -- origin: over the bat's middle, wheels where the bat touches the ground
        local spot = sub(sub(mul(up, WHEELS - bat_thick), mul(board_axes[1], MIDDLE[1])), mul(nose, MIDDLE[3]))
        local off = into(b, spot)
        local rx, ry, rz = angles({ into(b, board_axes[1]), into(b, up), into(b, nose) })
        call("ENTITY::ATTACH_ENTITY_TO_ENTITY", "h,h,i32,v3,v3,b,b,b,b,i32->", mine, g.obj, 0,
            off[1], off[2], off[3] + bat_mid, rx, ry, rz, false, false, false, false, 2)
        g.up = into(b, up)
    end
    -- one reading back once it lies still
    g.still = if g.at ~= nil and len(sub(at, g.at)) < 0.002 then g.still + dt else 0.0
    g.at = at
    if not g.told and g.still > 1.0 then
        g.told = true
        local zero, top = entity_at(mine, 0, 0, 0), entity_at(mine, 0, 1, 0)
        local wheels = entity_at(mine, MIDDLE[1], -WHEELS, MIDDLE[3])
        if zero ~= nil and top ~= nil and wheels ~= nil then
            log(string.format("6. GROUND CHECK: deck %.0f degrees off level, wheels %.1f cm from the bat's underside, board visible %s, bat visible %s",
                angle(sub(top, zero), { 0, 0, 1 }), 100 * math.abs(wheels[3] - (at[3] + b[3][3] * bat_mid - bat_thick)), visible(mine), visible(g.obj)))
        end
    end
end

local function drop_ground(g: Ground)
    if g.slot.req ~= 0 then
        call("VISE::_CREATE_RELEASE", "u32->b", g.slot.req)
    end
    if g.board ~= nil then
        call("ENTITY::DETACH_ENTITY", "h,b,b->", g.board, false, false)
        call("OBJECT::DELETE_OBJECT", "buf->", buffer.fromstring(g.board))
    end
end

-- before board_tick: hands the board over when she drops it or picks it up
local function ground_tick(ped: string, dt: number, held: boolean)
    if held then
        local obj = weapon_object(ped)
        if obj ~= nil then
            if obj ~= last_bat then
                local g = buffer.create(16)
                local okg, got = call("WEAPON::_GET_CURRENT_PED_WEAPON_GUID", "h,buf->b", ped, g)
                last_guid = if okg and got == true then g else nil
            end
            last_bat = obj
            remember_bat(obj)
        end
    end
    local has = has_it(ped)
    if had and not has then
        dropped_s = 0.0
        guid = nil
        log("6. the copy left her inventory: looking for it on the ground")
        lost_at_once = true
    elseif has then
        dropped_s = -1.0
    end
    had = has

    scan_s += dt
    given_s += dt
    local h: string? = nil
    if dropped_s >= 0 then
        dropped_s += dt
        h = find_dropped(ped, true)
        if h == nil and dropped_s > 3.0 then
            dropped_s = -1.0
            log("6. no dropped copy found near her")
        end
    elseif scan_s > 1.0 and given_s > 2.0 and want ~= "equip" then -- one that came back after she walked away
        scan_s = 0.0
        h = find_dropped(ped, false)
    end
    if h ~= nil then
        local g: Ground = { obj = h, slot = { req = 0, asked = 0.0 }, board = nil, still = 0.0, told = false, age = 0.0, fresh = dropped_s >= 0, guid = if dropped_s >= 0 then last_guid else nil }
        if dropped_s >= 0 and board ~= nil then
            g.board, board = board, nil -- the board from her hand
            call("ENTITY::DETACH_ENTITY", "h,b,b->", g.board, false, false)
        end
        dropped_s, last_bat, last_guid = -1.0, nil, nil
        table.insert(ground, g)
    end

    for i = #ground, 1, -1 do
        local g = ground[i]
        g.age += dt
        if not exists(g.obj) or attached(g.obj) then
            log("6. the board on the ground is " .. (if has then "picked up again" else "gone"))
            if has and board == nil and hand_slot.req == 0 and g.board ~= nil and held then
                board, g.board = g.board, nil -- back into her hand
                call("ENTITY::DETACH_ENTITY", "h,b,b->", board, false, false)
            end
            drop_ground(g)
            table.remove(ground, i)
        else
            local okv, v = call("ENTITY::IS_ENTITY_VISIBLE", "h->b", g.obj)
            local hide = g.board ~= nil or not board_failed -- no board to show: leave the bat
            if okv and v == hide then
                call("ENTITY::SET_ENTITY_VISIBLE", "h,b->", g.obj, not hide)
            end
            if g.board == nil then
                g.board = spawn_board(g.slot, g.obj, dt)
            else
                settle(g, dt)
                keep_visible(g.board)
            end
        end
    end
end

---------------------------------------------------------------------------------------------------
-- 9. the skate mod's own board (vise-skate chain50 or newer, over VISE's events). A dropped copy becomes that
-- board: it rolls, can be ridden and picked up the skate mod's way. While the skate mod has the board (loose, in
-- hand or ridden) she has no copy: the game keeps a bat only in her hands and throws it on the ground as soon as
-- the skate mod empties them (run of 2026-12-29). When the skate mod puts its board away the copy is back.
-- The skate mod's row "Skateboard as weapon" in the wheel says so with weapon = true: then it is drawn as well.
-- Without that skate mod nothing answers, and the board model on the game's pickup stays as it is.
-- From chain58 on the skate mod sees to it that the game lets her put the copy away (stays = true in its events): then the
-- copy is in her inventory all the time the board is hers, and only what follows "keeps" below is different.
local ANSWER_S = 2.0
local WEAPON_SLOTS = 0x5FF915FB -- SLOTID_WEAPON_CONTAINER (VendreArmes, measured in game)
local skate_says: { any } = {} -- what the skate mod sent, handled in the tick (no natives in a listener)
local skate_state = "away"
local skate_talks = false -- it tells us where its board is
local skate_at: V? = nil -- its place while it lies loose
local linked: string? = nil -- its board stands for a copy she had: who had it
local take_s = -1.0 -- asked the skate mod to carry the board: seconds since (-1: not)
local idle_s, retry_s = 0.0, 9.0 -- a copy that is hers but not in her hands
local draw = false -- asked for as a weapon: the copy is drawn too
local owed = false -- it put that board away: she gets the copy back
local asked_for: any = nil -- the ground board we asked it to take over
local asked_s = 0.0
local back_s = -1.0 -- giving the copy back: seconds since asked (-1: not)
local take_after = false -- it rolled off again before the copy was back
local taking_s = -1.0 -- taking the copy away because the board lies loose
local clear_h: string? = nil -- the pickup being removed
local clear_s = 0.0
local keeps = false -- a copy put away stays in her inventory (the skate mod says so)
local lent = false -- the copy came with the skate mod's board: it goes when that board is put away for good
local bare_s = 0.0 -- she carries the board and has no copy of it
local quiet_s = 99.0 -- since a copy was given that must not be drawn
local quiet_tries = 0
local cover_s = 0.0 -- our board stays hidden: the skate mod's is still on its way into that hand
local back_in_bag_s = 99.0 -- since one was put back because she can't draw it now
local stowed_s, stowed_told = 0.0, false

-- a shop, a mirror, a menu: no key counts
local skate_screen = false
vise.events.on("skate.screen", function(p: any)
    skate_screen = type(p) == "table" and p.open == true
end)
local function screen_open(): boolean
    if skate_screen then
        return true
    end
    local okc, own = call("CAMERA::IS_GAMEPLAY_CAM_RENDERING", "->b")
    local oki, idle = call("CAMERA::IS_CINEMATIC_CAM_RENDERING", "->b")
    if okc and own == false and oki and idle == false and skate_state ~= "riding" then
        return true
    end
    local oks, scene = call("ANIMSCENE::_IS_CUTSCENE_PLAYING", "->b")
    return oks and scene == true
end

vise.events.on("skate.board_dropped", function(p: any)
    if type(p) == "table" then
        table.insert(skate_says, { dropped = true, ok = p.ok == true, why = tostring(p.why or "") })
    end
end)
vise.events.on("skate.board", function(p: any)
    if type(p) == "table" and type(p.state) == "string" then
        skate_talks = true
        if p.state ~= "loose" then
            skate_at = nil
        elseif type(p.x) == "number" and type(p.y) == "number" and type(p.z) == "number" then
            skate_at = { p.x, p.y, p.z }
        end
        if p.state ~= "loose" then
            keeps = p.stays == true
        end
        table.insert(skate_says, { state = p.state, weapon = p.state == "away" and p.weapon == true, over = p.over == true })
    end
end)

vise.events.on("skate.board_taken", function(p: any)
    if type(p) == "table" and p.ok == false then
        table.insert(skate_says, { refused = tostring(p.why or "") })
    end
end)

-- the board stays hers without being the weapon: the skate mod carries it under her arm
local function ask_carry(why: string)
    take_s, retry_s = 0.0, 0.0
    pcall(vise.events.emit, "skate.board_take", {})
    log("9. asked the skate mod to carry the board: " .. why)
end

-- the inventory id of the copy while it is not in her hands: go through her weapon container
local function find_guid(ped: string): buffer?
    local oki, inv = call("INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED", "h->i32", ped)
    local root = buffer.create(64)
    if not oki or not call("INVENTORY::_INVENTORY_GET_CHARACTER_ROOT_GUID", "i32,buf->", inv, root) then
        return nil
    end
    local function child(parent: buffer, i: number): (buffer?, number, number)
        local g, f = buffer.create(64), buffer.create(256)
        local ok, found = call("INVENTORY::_INVENTORY_GET_INVENTORY_ITEM_CHILD", "i32,buf,i32,buf->b", inv, parent, i, g)
        if not ok or found ~= true then
            return nil, 0, 0
        end
        local oko, got = call("INVENTORY::INVENTORY_GET_INVENTORY_ITEM", "i32,buf,buf,b->b", inv, g, f, false)
        if not oko or got ~= true then
            return g, 0, 0
        end
        return g, buffer.readu32(f, 16), buffer.readu32(f, 36)
    end
    for i = 0, 199 do
        local g, _, slot = child(root, i)
        if g == nil then
            return nil
        end
        if slot == WEAPON_SLOTS then
            for k = 0, 199 do
                local w, item = child(g, k)
                if w == nil then
                    return nil
                end
                if item ~= 0 and (item == reg.item_hash or item == reg.spec_hash or item == weapon_hash()) then
                    return w
                end
            end
            return nil
        end
    end
    return nil
end

local function sell(ped: string, g: buffer): string
    local ok, r = call("WEAPON::_REMOVE_WEAPON_FROM_PED_BY_GUID", "h,buf,u32->i32", ped, g, SOLD)
    return tostring(if ok then r else "call failed")
end

local function clear_pickup(h: string)
    call("ENTITY::SET_ENTITY_VISIBLE", "h,b->", h, false)
    call("ENTITY::SET_ENTITY_AS_MISSION_ENTITY", "h,b,b->", h, true, true)
    call("OBJECT::DELETE_OBJECT", "buf->", buffer.fromstring(h))
end

-- the pickup lies still: ask the skate mod to put its board there
local function offer(g: Ground)
    local at, b = frame(function(x, y, z)
        return entity_at(g.obj, x, y, z)
    end)
    if at == nil then
        return
    end
    g.offered = true
    local mid = { at[1] + b[3][1] * bat_mid, at[2] + b[3][2] * bat_mid, at[3] + b[3][3] * bat_mid }
    local heading = math.deg(math.atan2(-b[3][1], b[3][2])) % 360
    asked_for, asked_s = g, 0.0
    pcall(vise.events.emit, "skate.board_drop", { x = mid[1], y = mid[2], z = mid[3] - bat_thick, heading = heading, vx = 0, vy = 0, vz = 0 })
    log(string.format("9. asked the skate mod for its board at %.1f, %.1f, %.2f, heading %.0f", mid[1], mid[2], mid[3] - bat_thick, heading))
end

local function take_over(ped: string, g: Ground)
    for i, other in ground do
        if other == g then
            table.remove(ground, i)
            break
        end
    end
    drop_ground(g)
    if g.guid ~= nil then -- a dropped weapon stays in the inventory's books: take it out, or it comes back twice
        log("9. dropped copy taken out of the inventory -> " .. sell(ped, g.guid))
    end
    clear_h, clear_s = g.obj, 0.0
    spent[g.obj] = true
    clear_pickup(g.obj)
    linked = ped
    log("9. the skate mod's own board lies there now")
end

local function real_tick(ped: string, dt: number, held: boolean)
    -- what it said since the last tick, in order
    local said = skate_says
    skate_says = {}
    for _, s in said do
        if s.dropped then
            local g = asked_for
            asked_for = nil
            if g ~= nil and table.find(ground, g) ~= nil then
                if s.ok then
                    take_over(ped, g)
                else
                    log("9. the skate mod keeps its board: " .. s.why)
                end
            end
        elseif s.refused then
            if take_s >= 0 then
                take_s = -1.0
                log("9. the skate mod can't carry it now: " .. s.refused)
            end
        elseif s.state ~= skate_state or s.weapon then
            skate_state = s.state
            if (skate_state == "hand" or skate_state == "kept") and take_s >= 0 then -- kept: hers, shown again after the car
                take_s = -1.0
                linked = ped
            end
            log("9. skate mod's board: " .. skate_state)
            draw = s.weapon == true
            owed = draw or (skate_state == "away" and linked == ped)
            if cover_s > 0 then
                cover_s = if skate_state == "away" and s.over then 0.56 else 0.0
            end
            if skate_state == "away" and lent then
                lent = false
                if not draw and not held then
                    owed = false
                    if has_it(ped) then
                        taking_s = 0.0
                    end
                end
            end
            if skate_state == "away" then
                linked = nil
            elseif keeps then
                if has_it(ped) then
                    linked = ped
                end
            elseif linked ~= nil then
                take_after = back_s >= 0
                if has_it(ped) and not held then
                    taking_s = 0.0
                end
            end
        end
    end

    -- the board is the skate mod's now: the copy the game threw down for it is one too many
    if skate_state == "hand" or skate_state == "riding" or skate_state == "kept" then
        for i = #ground, 1, -1 do
            local g = ground[i]
            if g.fresh and g.age < 3.0 and not (g.offered and not g.late) then
                table.remove(ground, i)
                drop_ground(g)
                clear_h, clear_s = g.obj, 0.0
                spent[g.obj] = true
                clear_pickup(g.obj)
                linked = ped
                log("9. from weapon to skating: the copy on the ground is taken away")
            end
        end
    end

    if lost_at_once then
        lost_at_once = false
        if keeps and quiet_s < 5.0 then
            quiet_tries = 99
            log("10. FAILED: the game throws the copy away all the same; the wheel stays without it")
        end
    end
    -- she carries the board: its copy belongs in her inventory, so that the wheel has it, but not in her hands
    quiet_s += dt
    local bare = keeps and skate_state == "hand" and not held and want == "none" and take_s < 0 and back_s < 0 and taking_s < 0
        and clear_h == nil and dropped_s < 0 and asked_for == nil and quiet_tries < 3 and not has_it(ped)
    bare_s = if bare then bare_s + dt else 0.0
    if bare_s > 0.8 and quiet_s > 10 and not screen_open() then
        bare_s, quiet_s, given_s = 0.0, 0.0, 0.0
        quiet_tries += 1
        lent = linked ~= ped
        linked = ped
        local ok, r = call("VISE::_GIVE_ITEM_TO_PED", "h,u32,i32->i32", ped, reg.item_hash or reg.spec_hash, 1)
        log("10. the board she carries goes into her weapons too -> " .. tostring(if ok then r else "call failed"))
    elseif skate_state == "hand" and quiet_s > 3 and quiet_s < 90 and has_it(ped) then
        quiet_s, quiet_tries = 99.0, 0
        log("10. the wheel has the board while she carries it")
    end

    if take_s >= 0 then
        take_s += dt
        if take_s > ANSWER_S then
            take_s = -1.0
            log("9. no answer from the skate mod: the copy stays where it is")
        end
    end
    -- hers but not in her hands (after a car, for example)
    retry_s += dt
    local spare = not held and skate_state == "away" and take_s < 0 and back_s < 0 and taking_s < 0 and want == "none" and given_s > 4.0
    idle_s = if spare then idle_s + dt else 0.0
    if idle_s > 1.0 and retry_s > 5.0 then
        idle_s = 0.0
        if has_it(ped) then
            local oki, inside = call("PED::IS_PED_IN_ANY_VEHICLE", "h,b->b", ped, false)
            if oki and inside == false then
                ask_carry("it is not in her hands")
            end
        end
    end

    if owed and not held then
        local okv, inside = call("PED::IS_PED_IN_ANY_VEHICLE", "h,b->b", ped, false)
        if has_it(ped) then
            owed = false
            if draw and want == "none" then
                want, want_s = "equip", 0.0
            end
        elseif okv and inside == false then
            owed, back_s, given_s = false, 0.0, 0.0
            local ok, r = call("VISE::_GIVE_ITEM_TO_PED", "h,u32,i32->i32", ped, reg.item_hash or reg.spec_hash, 1)
            log("9. copy given back -> " .. tostring(if ok then r else "call failed") .. (if draw then ", as a weapon" else ""))
            if draw and want == "none" then
                want, want_s = "equip", 0.0
            end
        end
    elseif owed then
        owed = false
    end

    if asked_for ~= nil then
        asked_s += dt
        if asked_s > ANSWER_S and not asked_for.late then
            asked_for.late = true -- a later yes still counts
            log("9. no answer from the skate mod: the board model stays on the pickup")
        end
    end

    if back_s >= 0 then
        back_s += dt
        if has_it(ped) then
            log(string.format("9. the copy is in her weapons after %.1f s, drawn %s", back_s, tostring(held)))
            back_s = -1.0
            if take_after and not held then
                taking_s = 0.0
            end
            take_after = false
        elseif back_s > 8.0 then
            log("9. FAILED: the copy did not come back in 8 s")
            back_s = -1.0
        end
    end

    if taking_s >= 0 then
        if taking_s == 0 then
            local g = find_guid(ped)
            log("9. board left her: copy taken away -> " .. (if g then sell(ped, g) else "its inventory id was not found"))
            if g == nil then
                taking_s = -1.0
            end
        end
        if taking_s >= 0 then
            taking_s += dt
            if not has_it(ped) then
                taking_s, had, guid = -1.0, false, nil -- ours, not a drop
            elseif taking_s > 4.0 then
                taking_s = -1.0
                log("9. the copy is still in her weapons after 4 s")
            end
        end
    end

    if clear_h ~= nil then
        clear_s += dt
        if not exists(clear_h) then
            log("9. pickup removed")
            spent[clear_h] = nil
            clear_h = nil
        elseif clear_s > 1.0 then
            log("9. pickup still there after 1 s: hidden, tried once more")
            clear_pickup(clear_h)
            clear_h = nil
        end
    end
end

---------------------------------------------------------------------------------------------------
-- minimap and map marker with our own picture, one per board that lies loose
local MARKER_PICTURE = "skateboard/marker.png" -- in the scripts folder
local MARKER_SIZE = 1.3 -- the picture is wide and low, so a bit over a normal marker
local STYLE_SAFEHOUSE = 0xFA79D23F -- the style VISE's own marker styles start from
type Mark = { id: number, at: V, seen: boolean, age: number }
local marks: { [string]: Mark } = {}
local mark_style: number? = nil
local mark_sprite: number? = nil
local mark_label: number? = nil
local mark_tried, mark_told = false, false

local function mark_setup()
    mark_tried = true
    local ok, err = pcall(function()
        local map = vise.gameui.map
        local sprite, why = map.sprite_add("skateboard", { image = MARKER_PICTURE, frame = "none" })
        if type(sprite) ~= "number" or sprite == 0 then
            error("picture refused: " .. tostring(why))
        end
        mark_sprite = sprite
        local style, why2 = map.style_add("skateboard", { parent = STYLE_SAFEHOUSE, sprite = sprite, sprite_color = 0xFFFFFF, size = MARKER_SIZE })
        if type(style) ~= "number" or style == 0 then
            error("style refused: " .. tostring(why2))
        end
        mark_style = style
        mark_label = vise.gameui.text_key("Skateboard")
    end)
    log("7. marker picture ready: " .. tostring(ok and mark_style ~= nil) .. (if ok then "" else " (" .. tostring(err) .. ")"))
end

local function mark_remove(h: string)
    local m = marks[h]
    if m ~= nil then
        local b = buffer.create(4)
        buffer.writei32(b, 0, m.id)
        call("MAP::REMOVE_BLIP", "buf->", b)
        marks[h] = nil
    end
end

local function mark_show(h: string, dt: number, told_at: V?)
    local at = told_at or vec(call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", h, true))
    if at == nil then
        return
    end
    if not mark_tried then
        mark_setup()
    end
    if mark_style == nil then
        return
    end
    local m = marks[h]
    if m ~= nil then
        m.seen = true
        m.age += dt
        if m.age > 2 then -- the game can drop a marker by itself (it then reads as 0, 0, 0)
            m.age = 0
            local ok, x, y = call("MAP::GET_BLIP_COORDS", "i32->v3", m.id)
            if ok and x == 0 and y == 0 then
                marks[h] = nil
                m = nil
            end
        end
    end
    if m == nil then
        local ok, id = call("MAP::BLIP_ADD_FOR_COORDS", "u32,v3->i32", mark_style, at[1], at[2], at[3])
        if ok and type(id) == "number" and id ~= 0 then
            marks[h] = { id = id, at = at, seen = true, age = 0 }
            if mark_label ~= nil then
                call("MAP::_BLIP_SET_TEXT_BY_HASH", "i32,u32->", id, mark_label)
            end
            log(string.format("7. marker on at %.1f, %.1f", at[1], at[2]))
        elseif not mark_told then
            mark_told = true
            log("7. the game made no marker: " .. tostring(id))
        end
    elseif len(sub(at, m.at)) > 0.5 then
        m.at = at
        call("MAP::SET_BLIP_COORDS", "i32,v3->b", m.id, at[1], at[2], at[3])
    end
end

-- The skate mod's own board, left behind: its object is found by model and looked at from here only.
-- She counts as having it while it is attached, hidden, or within reach of her (under her feet or in her hand).
local LOOSE_FROM, HAD_WITHIN = 3.0, 2.0
local skate: string? = nil
local skate_loose = false
local skate_scan = 0.0
local TOLD = "skate" -- marker of the board whose place the skate mod tells us (chain50 or newer)

local function our_board(h: string): boolean
    if h == board then
        return true
    end
    for _, g in ground do
        if g.board == h then
            return true
        end
    end
    return false
end

local function is_skates(h: any): boolean -- made by a script (shop displays are not) and not one of ours
    if not valid(h) or not exists(h) or our_board(h) then
        return false
    end
    local ok, made = call("ENTITY::IS_ENTITY_A_MISSION_ENTITY", "h->b", h)
    return ok and made == true
end

-- Only the nearest one is asked for. Never list all objects here (VISE::_POOL_SNAPSHOT): the game gives every
-- listed object a script handle and stops with a breakpoint when it has none left (crash of 2026-12-29).
local function find_skates(her: V): string?
    local key = vise.mm3_64(BOARD_MODEL)
    local ok, h = call("OBJECT::GET_CLOSEST_OBJECT_OF_TYPE", "v3,f32,u64,u64,b->h", her[1], her[2], her[3], 100.0, key, 0, true)
    if ok and is_skates(h) then
        return h
    end
    return nil
end

local function marks_tick(ped: string, dt: number)
    for _, m in marks do
        m.seen = false
    end
    for _, g in ground do
        if g.board ~= nil then
            mark_show(g.obj, dt)
        end
    end
    local her = vec(call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", ped, true))
    if her ~= nil and skate_talks then
        skate = nil
        if skate_at == nil then
            skate_loose = false
        else
            skate_loose = len(sub(skate_at, her)) > (if skate_loose then HAD_WITHIN else LOOSE_FROM)
            if skate_loose then
                mark_show(TOLD, dt, skate_at)
            end
        end
    elseif her ~= nil then
        skate_scan += dt
        if skate ~= nil and not exists(skate) then
            skate, skate_loose = nil, false
        end
        if skate == nil and skate_scan > 1.0 then
            skate_scan = 0.0
            skate = find_skates(her)
            if skate ~= nil then
                log("7. skate mod's board found")
            end
        end
        if skate ~= nil then
            local at = vec(call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", skate, true))
            local okv, shown = call("ENTITY::IS_ENTITY_VISIBLE", "h->b", skate)
            if at == nil or not okv or shown ~= true or attached(skate) then
                skate_loose = false
            else
                local away = len(sub(at, her))
                skate_loose = away > (if skate_loose then HAD_WITHIN else LOOSE_FROM)
            end
            if skate_loose then
                mark_show(skate, dt)
            end
        end
    end
    for h, m in marks do
        if not m.seen then
            mark_remove(h)
            log("7. marker off")
        end
    end
end

local function marks_unload()
    for h in marks do
        mark_remove(h)
    end
    pcall(function()
        if mark_label ~= nil then
            vise.gameui.text_key_release(mark_label)
        end
        if mark_style ~= nil then
            vise.gameui.map.style_remove(mark_style)
        end
        if mark_sprite ~= nil then
            vise.gameui.map.sprite_remove(mark_sprite)
        end
    end)
end

---------------------------------------------------------------------------------------------------
-- the weapon picture at the top left: the game takes it from the bat our copy was made from, so the bat's
-- picture is answered with the skateboard's. While she carries a real bat too, only as long as she holds the board.
local HUD_PICTURE = "skateboard/icon.png" -- the wheel's icon, in the scripts folder
local hud_key: any = nil
local hud_tried, hud_on = false, false

local function hud_set(on: boolean)
    local ok, done, why = pcall(function()
        return vise.gameui.picture_bind(vise.mm3_64(TEMPLATE), if on then hud_key else nil)
    end)
    hud_on = on
    log("8. top left picture: " .. (if on then "skateboard" else "bat again") .. ", " .. (if ok and done == true then "ok" else "refused: " .. tostring(if ok then why else done)))
end

local function hud_tick(ped: string, held: boolean)
    local real, has_real = call("WEAPON::HAS_PED_GOT_WEAPON", "h,u32,i32,b->b", ped, reg.template_weapon_hash, 0, false)
    local on = held or (has_it(ped) and real and has_real ~= true)
    if on and not hud_tried then
        hud_tried = true
        local ok, key, why = pcall(function()
            return vise.gameui.picture_load(HUD_PICTURE, "skateboard_weapon_icon")
        end)
        hud_key = if ok then key else nil
        if not hud_key then
            log("8. top left picture not loaded: " .. tostring(if ok then why else key))
        end
    end
    if hud_key and on ~= hud_on then
        hud_set(on)
    end
end

local function hud_unload()
    if hud_on then
        hud_set(false)
    end
    if hud_key then
        pcall(function()
            vise.gameui.picture_release(hud_key)
        end)
    end
end

-- a copy that is put away may hang on her body as a bat: hidden, the board is the one she carries
local function stowed_tick(ped: string, dt: number, held: boolean)
    stowed_s += dt
    if held or not keeps or stowed_s < 0.2 or not has_it(ped) then
        return
    end
    stowed_s = 0.0
    local list: { string } = {}
    if last_bat ~= nil then
        table.insert(list, last_bat)
    end
    local ok, x, y, z = call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", ped, true)
    if ok and bat_model ~= nil and type(x) == "number" then
        local okc, h = call("OBJECT::GET_CLOSEST_OBJECT_OF_TYPE", "v3,f32,u64,u64,b->h", x, y, z, 1.5, bat_model, 0, false)
        if okc and valid(h) then
            table.insert(list, h)
        end
    end
    for _, h in list do
        if exists(h) and attached(h) and not known(h) and weapon_type(h) == weapon_hash() then
            local okv, v = call("ENTITY::IS_ENTITY_VISIBLE", "h->b", h)
            if okv and v == true then
                call("ENTITY::SET_ENTITY_VISIBLE", "h,b->", h, false)
            end
            if not stowed_told then
                stowed_told = true
                log("10. put away, the bat hangs on her body: hidden, it was visible " .. tostring(v))
            end
        end
    end
end

local function board_tick(ped: string, dt: number, held: boolean)
    local obj = if held then weapon_object(ped) else nil
    if obj == nil then
        if bat ~= nil then
            bat, looked = nil, false
        end
        if dropped_s < 0 or dropped_s > 0.5 then -- just dropped: the board waits for its place on the ground
            delete_board()
        end
        return
    end
    if obj ~= bat then
        bat, looked = obj, false
        call("ENTITY::SET_ENTITY_VISIBLE", "h,b->", obj, false)
        log("2. bat object " .. obj .. " hidden: visible now " .. visible(obj))
        if board ~= nil then
            call("ENTITY::DETACH_ENTITY", "h,b,b->", board, false, false)
        end
    else
        -- the game may show it again (a new draw keeps the handle); hide again quietly
        local okv, v = call("ENTITY::IS_ENTITY_VISIBLE", "h->b", obj)
        if okv and v == true then
            call("ENTITY::SET_ENTITY_VISIBLE", "h,b->", obj, false)
        end
    end
    if board_failed then
        return
    end
    if board == nil then
        board = spawn_board(hand_slot, obj, dt)
        return
    end
    grip_tick(ped, obj, dt)
    if cover_s > 0 then
        local okv, v = call("ENTITY::IS_ENTITY_VISIBLE", "h->b", board)
        if okv and v == true then
            call("ENTITY::SET_ENTITY_VISIBLE", "h,b->", board, false)
        end
        return
    end
    keep_visible(board)
    if not looked then
        looked = true
        log("3. board visible " .. visible(board) .. ", bat visible " .. visible(obj))
    end
end

---------------------------------------------------------------------------------------------------
-- 5. hits (read only): watch whoever she targets and the nearest car while she holds it
local watched: { [string]: { kind: string, hp: number, hits: number } } = {}
local look_s = 0.0
local swings = 0
local swinging = false

local function hp(h: string): number
    local ok, v = call("ENTITY::GET_ENTITY_HEALTH", "h->i32", h)
    return if ok and type(v) == "number" then v else -1
end

local function car_health(h: string): number
    local ok, v = call("VEHICLE::GET_VEHICLE_BODY_HEALTH", "h->f32", h)
    return if ok and type(v) == "number" then v else -1
end

local function by_her(h: string, ped: string): string
    local ok, v = call("ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY", "h,h,b,b->b", h, ped, true, true)
    return if ok then tostring(v) else "?"
end

local function health_of(h: string, kind: string): number
    return if kind == "car" then car_health(h) else hp(h)
end

local function watch(h: string, kind: string)
    if watched[h] == nil then
        local n = 0
        for _ in watched do
            n += 1
        end
        if n >= 8 then
            return
        end
        watched[h] = { kind = kind, hp = health_of(h, kind), hits = 0 }
    end
end

local function hits_tick(ped: string, dt: number, held: boolean)
    if not held then
        if next(watched) ~= nil then
            table.clear(watched)
        end
        return
    end
    local okm, m = call("PED::IS_PED_PERFORMING_MELEE_ACTION", "h->b", ped)
    local now = okm and m == true
    if now and not swinging then
        swings += 1
        log(string.format("4. swing %d started", swings))
    end
    swinging = now
    look_s += dt
    if look_s >= 0.1 then
        look_s = 0.0
        local ok, t = call("PED::GET_MELEE_TARGET_FOR_PED", "h->h", ped)
        if ok and valid(t) then
            watch(t, "person")
        end
        local okp, x, y, z = call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", ped, true)
        if okp and type(x) == "number" then
            local okc, c = call("VEHICLE::GET_CLOSEST_VEHICLE", "v3,f32,u64,i32->h", x, y, z, 4.0, 0, 70)
            if okc and valid(c) then
                watch(c, "car")
            end
        end
    end
    for h, w in watched do
        local v = health_of(h, w.kind)
        if v >= 0 and w.hp >= 0 and v < w.hp then
            w.hits += 1
            log(string.format("5. HIT %s %d: %s %.0f -> %.0f, damaged by her %s (swings seen %d)",
                w.kind, w.hits, if w.kind == "car" then "body" else "health", w.hp, v, by_her(h, ped), swings))
        end
        if v >= 0 then
            w.hp = v
        end
    end
end

---------------------------------------------------------------------------------------------------
local held_was = false
local function empty_hands(ped: string, w: number): boolean
    if w == 0 or w == 0x5595784F or w == 0xA2719263 then -- unarmed: the game scripts' value and the older name's
        return true
    end
    local ok, bare = call("WEAPON::_GET_DEFAULT_UNARMED_WEAPON_HASH", "h->u32", ped)
    return ok and bare == w
end
local wheel_s = 9.0 -- since the weapon wheel's button was last down (L1, or Tab)

-- in her hands though it should not be: a copy only given to have it in the wheel, or picked while the board is under her
-- feet or lies somewhere. Back into her inventory with it.
local function back_in_bag(ped: string, dt: number): boolean
    back_in_bag_s += dt
    local quiet = quiet_s < 2.0 and wheel_s > 1.0
    if not keeps or held_was or want ~= "none" or not (quiet or skate_state == "riding" or skate_state == "loose") then
        return false
    end
    if back_in_bag_s > 0.25 then
        back_in_bag_s = 0.0
        local ok, bare = call("WEAPON::_GET_DEFAULT_UNARMED_WEAPON_HASH", "h->u32", ped)
        call("WEAPON::SET_CURRENT_PED_WEAPON", "h,u32,b,i32,b,b,i32->", ped, if ok and type(bare) == "number" and bare ~= 0 then bare else 0x5595784F, true, 0, false, false, 0)
        log(if quiet then "10. the game drew it by itself: put away" else "10. picked in the wheel, but her board is " .. skate_state .. ": put away")
    end
    local obj = weapon_object(ped)
    if obj ~= nil then
        call("ENTITY::SET_ENTITY_VISIBLE", "h,b->", obj, false)
    end
    return true
end

---------------------------------------------------------------------------------------------------
-- 11. the board lies at her feet: the game's pickup prompt, by its own action, so it draws the player's own button
local PICKUP = 0xE6360A8E -- INPUT_PICKUP: what the game's weapon pickups use
local PROMPT_LABEL = 0x534B4201 -- and the one after it, by turns: a label's text is read once
local PICK_NEAR, TAP_S = 1.8, 0.3
local pick_prompt: { id: number, text: string }? = nil
local pick_n, pick_fail, pick_wait = 0, false, 0.0
local pick_down = -1.0 -- how long the button has been down (-1: up, -2: it was down before she got here)
local rest_at: V? = nil
local rest_s = 0.0
local bat_group: number? = nil

local function pick_hide()
    local p = pick_prompt
    if p ~= nil then
        pick_prompt = nil
        call("HUD::_UI_PROMPT_DELETE", "i32->", p.id)
    end
    pick_down = -2.0
end

local function pick_show(text: string)
    local p = pick_prompt
    if p ~= nil then
        local okv, there = call("HUD::_UI_PROMPT_IS_VALID", "i32->b", p.id)
        if p.text == text and not (okv and there == false) then
            return
        end
        pick_prompt = nil
        call("HUD::_UI_PROMPT_DELETE", "i32->", p.id)
    end
    if pick_fail then
        return
    end
    pick_n = 1 - pick_n
    local label = PROMPT_LABEL + pick_n
    local okt, set = pcall(function()
        return (vise :: any).gameui.text_set(label, text)
    end)
    local oki, id = false, nil :: any
    if okt and set ~= false then
        oki, id = call("HUD::_UI_PROMPT_REGISTER_BEGIN", "->i32")
    end
    if not oki or type(id) ~= "number" or id == 0 then
        pick_fail = true
        log("11. the game made no prompt; the button works without")
        return
    end
    for _, t in { 7, 17, 18 } do
        call("HUD::_UI_PROMPT_SET_TYPE", "i32,i32->", id, t)
    end
    call("HUD::_UI_PROMPT_SET_CONTROL_ACTION", "i32,u32->i32", id, PICKUP)
    call("HUD::_UI_PROMPT_SET_STANDARD_MODE", "i32,i32->", id, 0)
    call("HUD::UI_PROMPT_SET_TEXT", "i32,u32->", id, label)
    for _, a in { 14, 17, 18 } do
        call("HUD::_UI_PROMPT_SET_ATTRIBUTE", "i32,i32,b->", id, a, true)
    end
    call("HUD::_UI_PROMPT_SET_VISIBLE", "i32,b->", id, true)
    call("HUD::_UI_PROMPT_SET_ENABLED", "i32,b->", id, true)
    call("HUD::_UI_PROMPT_END_REGISTRATION", "i32->", id)
    pick_prompt = { id = id, text = text }
    log("11. prompt: " .. text)
end

local function weapon_group(w: number): number
    local ok, g = call("WEAPON::GET_WEAPONTYPE_GROUP", "u32->i32", w)
    return if ok and type(g) == "number" then g else 0
end

local function pick_tick(ped: string, dt: number, now: number)
    pick_wait = math.max(0.0, pick_wait - dt)
    local at = if skate_state == "loose" then skate_at else nil
    if at == nil then
        rest_at = nil
        if pick_prompt ~= nil then
            pick_hide()
        end
        return
    end
    if rest_at == nil or len(sub(at, rest_at)) > 0.3 then
        rest_at, rest_s = at, 0.0
    end
    rest_s += dt
    local near = false
    local ok, x, y, z = call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", ped, true)
    if ok and type(x) == "number" and rest_s > 0.7 and pick_wait <= 0 and want == "none" and take_s < 0 and back_s < 0 and taking_s < 0 and asked_for == nil then
        near = math.sqrt((x - at[1]) ^ 2 + (y - at[2]) ^ 2) < PICK_NEAR and math.abs(z - at[3]) < 1.6
    end
    if near then
        local okv, inside = call("PED::IS_PED_IN_ANY_VEHICLE", "h,b->b", ped, false)
        local okr, down = call("PED::IS_PED_RAGDOLL", "h->b", ped)
        near = not (okv and inside == true) and not (okr and down == true) and not screen_open()
    end
    if not near then
        if pick_prompt ~= nil or pick_down ~= -2.0 then
            pick_hide()
        end
        return
    end
    if bat_group == nil then
        bat_group = weapon_group(vise.joaat(TEMPLATE))
    end
    local swap = not empty_hands(ped, now) and bat_group ~= 0 and weapon_group(now) == bat_group
    pick_show(if swap then "Swap for skateboard" else "Pick up skateboard")
    local okp, pressed = call("PAD::IS_CONTROL_PRESSED", "i32,u32->b", 0, PICKUP)
    if okp and pressed == true then
        if pick_down >= 0 then
            pick_down += dt
        elseif pick_down == -1.0 then
            pick_down = 0.0
        end
        return
    end
    local tap = pick_down >= 0 and pick_down <= TAP_S
    pick_down = -1.0
    if tap then
        pick_hide()
        pick_wait = 2.5
        pcall(vise.events.emit, "skate.board_pick", {})
        log("11. " .. (if swap then "swapped for" else "picks up") .. " the board as a weapon, she had " .. hex(now))
    end
end

vise.on_tick(function(dt: number)
    local step = if dt > 0 and dt < 0.25 then dt else 1 / 60
    local ped = player()
    if ped == nil then
        return
    end
    if reg == nil then
        if attempts < 30 and in_world(ped) then
            world_s += step
            retry += step
            if world_s >= 2.0 and (attempts == 0 or retry >= 1.5) then
                retry = 0.0
                try_register()
            end
        else
            world_s = 0.0
        end
        return
    end

    if vise.input.just_pressed(KEY) and want == "none" and not screen_open() then
        if has_it(ped) then
            want = "remove"
            remove(ped, step, true)
        else
            give(ped)
        end
    elseif want == "equip" then
        equip(ped, step)
    elseif want == "remove" then
        remove(ped, step, false)
    end

    local now = current_weapon(ped)
    local held = now == weapon_hash()
    local okw, wheel = pcall(function()
        return vise.input.pad_is_down("LB") or vise.input.is_key_down(0x09)
    end)
    wheel_s = if okw and wheel == true then 0.0 else wheel_s + step
    cover_s = math.max(0.0, cover_s - step)
    if held and back_in_bag(ped, step) then
        held = false
    end
    if held ~= held_was then
        held_was = held
        log(if held then "in her hands" else "not in her hands")
        pcall(vise.events.emit, "skate.weapon", { held = held }) -- Triangle is the skate mod's while she holds it
        if held and skate_state == "hand" then -- one board: the skate mod's goes away, ours is in her hand
            cover_s = 0.5
            pcall(vise.events.emit, "skate.board_stow", {})
            log("9. asked the skate mod to put its board away")
        elseif not held and skate_state == "away" and want == "none" and (wheel_s < 1.0 or not empty_hands(ped, now)) then
            ask_carry("the wheel or another weapon, now " .. hex(now)) -- else it was dropped or thrown
        end
    end
    ground_tick(ped, step, held)
    real_tick(ped, step, held)
    for _, g in ground do
        if g.fresh and not g.offered and take_s < 0 and skate_state ~= "hand" and skate_state ~= "kept" and skate_state ~= "riding" and (asked_for == nil or asked_for.late) and g.still > 0.3 then
            offer(g)
            break
        end
    end
    board_tick(ped, step, held)
    stowed_tick(ped, step, held)
    pick_tick(ped, step, now)
    marks_tick(ped, step)
    hud_tick(ped, held)
    hits_tick(ped, step, held)
end)

vise.on_unload(function(reason: string)
    if held_was then
        pcall(vise.events.emit, "skate.weapon", { held = false })
    end
    pick_hide()
    marks_unload()
    hud_unload()
    delete_board()
    for _, g in ground do
        drop_ground(g)
        call("ENTITY::SET_ENTITY_VISIBLE", "h,b->", g.obj, true)
    end
    ground = {}
    local ped = player()
    if ped ~= nil and reg ~= nil and guid ~= nil then
        call("WEAPON::_REMOVE_WEAPON_FROM_PED_BY_GUID", "h,buf,u32->i32", ped, guid, SOLD)
        log("unload (" .. reason .. "): copy taken away")
    end
end)

log("loaded: waits until she is in the world, then registers " .. LABEL)
