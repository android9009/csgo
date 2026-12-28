-- [[nl-animfix v1]]
--
-- Starts the animation fix that ships with the loader.
--
-- "Animating Library.lua" is a library, not a script: the file ends with
--     return function(processed, ret) return data:Work(processed, ret) end
-- so loading it installs nothing. Nothing in the build calls that function,
-- which means the animation fix was sitting in the cloud folder doing exactly
-- nothing. This is the missing call.
--
-- With `processed = true` the library installs what actually makes it an
-- animation fix:
--   * an inline hook on CBasePlayer::UpdateClientSideAnimation, located with
--     "8B F1 80 BE ? ? ? ? ? 74 36" minus 5 in client.dll,
--   * the studio render hook and the override view hook,
--   * its net_update_start / net_update_end / createmove / render callbacks.
--
-- From there it samples every enemy itself (networked m_vecOrigin + simulation
-- time + a captured pose, newest first, 32 deep) and, inside the hooked
-- update, moves the model to that sample and rebuilds the bones from the
-- matching pose. It does not need lagrecord for that - the samples are its own.
--
-- Second argument `ret = true` only skips the author's banner in the console.

local LOG = "[nl-animfix] "

if _G.__nl_animfix_started then
    return { started = false, reason = "already started" }
end

local ok_require, library = pcall(require, "animating")
if not ok_require then
    print(LOG .. "require('animating') failed: " .. tostring(library))
    return { started = false, reason = "require failed" }
end

if type(library) ~= "function" then
    print(LOG .. "the animating library did not return its entry point (got " ..
          type(library) .. ")")
    return { started = false, reason = "bad library" }
end

-- processed = true installs the hooks, ret = true skips the banner
local ok_start, meta = pcall(library, true, true)
if not ok_start then
    print(LOG .. "start failed: " .. tostring(meta))
    return { started = false, reason = "start failed" }
end

_G.__nl_animfix_started = true

-- the library hands back its public interface table (GetPoses, GetLayers,
-- GetAbsYaw, GetDesyncDelta, New, ...); a nil here means it returned nothing
local has_api = type(meta) == "table" and meta.GetPoses ~= nil
print(LOG .. "animation fix started" .. (has_api and " (api present)" or ""))

return {
    started = true,
    meta    = meta,
}
