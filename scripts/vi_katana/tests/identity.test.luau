-- Katana world/UI identity: the stock Machete world model swaps to the prop
-- around the player, and losing the carrier on a drop refreshes that swap so
-- the dropped pickup renders as the Katana prop (its prompt label stays renamed
-- by vise.gameui.text_override while built-in Katana mode is enabled).

local T = require("vise_test")

local CARRIER = 0xED6E6008

local function setup()
    T.fake("PLAYER::PLAYER_PED_ID", "h", 7)
    T.fake("ENTITY::DOES_ENTITY_EXIST", "b", true)
    T.fake("ENTITY::IS_ENTITY_DEAD", "b", false)
    T.fake("ENTITY::GET_ENTITY_COORDS", "v3", { 10.0, 20.0, 30.0 })
    T.fake("PED::IS_PED_IN_ANY_VEHICLE", "b", false)
    T.fake("TASK::IS_PED_SPRINTING", "b", false)
    T.fake("WEAPON::HAS_PED_GOT_WEAPON", "b", true)
    T.fake("WEAPON::GET_SELECTED_PED_WEAPON", "u32", CARRIER)
    T.fake("PED::IS_PED_PERFORMING_MELEE_ACTION", "b", false)
    T.fake("STREAMING::IS_MODEL_VALID", "b", true)
    T.fake("STREAMING::HAS_MODEL_LOADED", "b", true)
    T.fake("VISE::_CREATE_OBJECT", "i32", 1)
    T.fake("OBJECT::GET_CLOSEST_OBJECT_OF_TYPE", "h", 2)
    T.fake("ENTITY::GET_ENTITY_MODEL", "u64", 0x5BA63CC5)
    T.fake("PED::GET_PED_BONE_INDEX", "i32", 42)
    T.fake("ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY", "b", true)
end

T.test("world model swap replaces w_me_machete_01 with vi_katana_prop and refreshes on a drop", function()
    setup()
    T.wait(200)
    local swaps = T.calls("ENTITY::CREATE_MODEL_SWAP", "v3,f32,u64,u64,b")
    T.truthy(#swaps >= 1, "world model swap was not installed")
    T.truthy(swaps[1][2] >= 60.0, "swap radius should cover the area around the player")
    T.logged("world model swap active: w_me_machete_01 -> vi_katana_prop")

    local before = #swaps
    T.fake("WEAPON::GET_SELECTED_PED_WEAPON", "u32", 0)
    T.fake("WEAPON::HAS_PED_GOT_WEAPON", "b", false)
    T.wait(120)
    T.logged("drop detected: refreshing world model swap to the Katana prop")
    local after = #T.calls("ENTITY::CREATE_MODEL_SWAP", "v3,f32,u64,u64,b")
    T.truthy(after > before, "dropping the carrier should reinstall the swap around the pickup")
    T.truthy(#T.calls("ENTITY::REMOVE_MODEL_SWAP", "v3,f32,u64,u64,b") >= 1,
        "the old swap must be removed before refreshing")
end)
