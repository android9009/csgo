-- [[nl-lagrecord v4]]
-- Lag records: simulation time, choke count and origin per record, newest first.
-- Loader edition - the engine scans are guarded, so a client update that moves a
-- pattern only costs the clock correction instead of the whole library.

local reloaded_0_0 = cvar and cvar.sv_maxunlag or nil

local function scan_uint32(pattern, offset)
    local ok, address = pcall(utils.opcode_scan, "engine.dll", pattern, offset)
    if not ok or address == nil then
        return nil
    end
    local cast_ok, pointer = pcall(ffi.cast, "uint32_t*", address)
    if not cast_ok then
        return nil
    end
    return pointer
end

local reloaded_0_1 = scan_uint32("03 05 ? ? ? ? 83 CF 10", 2)

local reloaded_0_2 = scan_uint32("2B 05 ? ? ? ? 03 05 ? ? ? ? 83 CF 10", 2)



-- Newest first. The list is capped so a long round cannot grow it without
-- bound, but the cap has to hold a full `sv_maxunlag` window or the deepest
-- records are unreachable: at 64 tick a second is 64 snapshots, and a choking
-- enemy produces fewer of them than the tickrate suggests. The melee/taser
-- policy below deliberately shoots the oldest usable record, so 32 was cutting
-- the window in half.
local RECORD_LIMIT = 64

local function reloaded_0_3(arg_1_0, arg_1_1)

	local list = {}

	list[1] = arg_1_1

	for _, record in pairs(arg_1_0) do
		if record ~= nil then
			list[#list + 1] = record
			if #list >= RECORD_LIMIT then
				break
			end
		end
	end

	return list
end



-- Records have to carry the networked origin (m_vecOrigin), not the interpolated
-- position the renderer uses. Everything downstream - selection, the backtrack
-- path and the animation fix - compares records against server simulation
-- times, so an interpolated origin is wrong by up to a few units and drifts
-- with ping.
local function networked_origin(player)
    local ok, origin = pcall(function()
        return player.m_vecOrigin
    end)

    if ok and origin ~= nil and tonumber(origin.x) ~= nil
        and (math.abs(origin.x) > 0.001 or math.abs(origin.y) > 0.001 or math.abs(origin.z) > 0.001) then
        return origin
    end

    local ok_fallback, fallback = pcall(function()
        return player:get_origin()
    end)

    if ok_fallback then
        return fallback
    end

    return nil
end

local reloaded_0_4



;(function()

	local reloaded_2_0 = {}



	local function reloaded_2_1(arg_3_0)

		assert(type(arg_3_0) == "function", "callback has to be a function")



		local reloaded_3_0 = false



		for iter_3_0, iter_3_1 in pairs(reloaded_2_0) do

			if iter_3_1 == arg_3_0 then

				reloaded_3_0 = true



				break

			end

		end



		if reloaded_3_0 then

			error("the function callback is already registered", 3)

		end



		table.insert(reloaded_2_0, arg_3_0)

	end



	local function reloaded_2_2(arg_4_0)

		assert(type(arg_4_0) == "function", "callback has to be a function")



		for iter_4_0, iter_4_1 in pairs(reloaded_2_0) do

			if iter_4_1 == arg_4_0 then

				table.remove(reloaded_2_0, iter_4_0)



				return true

			end

		end



		return false

	end



	local function reloaded_2_3()

		return reloaded_2_0

	end



	local function reloaded_2_4(...)

		local reloaded_6_0 = false



		for iter_6_0, iter_6_1 in ipairs(reloaded_2_0) do

			local reloaded_6_1, reloaded_6_2 = pcall(iter_6_1, ...)



			if reloaded_6_1 == true and reloaded_6_2 == true then

				reloaded_6_0 = true



				break

			end

		end



		return reloaded_6_0

	end



	reloaded_0_4 = {

		register = reloaded_2_1,

		unregister = reloaded_2_2,

		fire_callback = reloaded_2_4,

		get_list = reloaded_2_3

	}

end)()



local reloaded_0_5 = new_class():struct("lagrecord")({

	local_player_tickbase = 0,

	estimated_tickbase = 0,

	data = {},

	purge = function(arg_7_0, arg_7_1)

		if arg_7_1 == nil then

			arg_7_0.estimated_tickbase = 0

			arg_7_0.local_player_tickbase = 0

			arg_7_0.data = {}



			return

		end



		arg_7_0.data[arg_7_1:get_index()] = {}

	end,

	track_time = function(arg_8_0, arg_8_1)

		arg_8_0.estimated_tickbase = globals.estimated_tickbase



		if arg_8_1.choked_commands == 0 then

			local player = entity.get_local_player()

			-- nil while connecting / on the menu: reading m_nTickBase would throw
			-- out of the createmove callback and kill the tracker
			if player ~= nil then

				arg_8_0.local_player_tickbase = player.m_nTickBase

			end

		end

	end,

	get_server_time = function(arg_9_0, arg_9_1)

		local reloaded_9_0 = globals.client_tick + globals.clock_offset



		if reloaded_0_1 ~= nil and reloaded_0_2 ~= nil then

			local reloaded_9_1 = reloaded_0_1[0] - reloaded_0_2[0]

			local reloaded_9_2 = math.floor(1 / globals.tickinterval) / 8



			if reloaded_9_1 > 0 and reloaded_9_1 < reloaded_9_2 then

				reloaded_9_0 = reloaded_9_0 + reloaded_9_1

			end

		end



		return arg_9_1 ~= true and to_time(reloaded_9_0) or reloaded_9_0

	end,

	get_player_time = function(arg_10_0, arg_10_1, arg_10_2)

		assert(arg_10_1 ~= nil and arg_10_1.get_simulation_time ~= nil, "invalid player")



		if arg_10_1 == entity.get_local_player() then

			local reloaded_10_0 = arg_10_0.local_player_tickbase



			return arg_10_2 ~= true and to_time(reloaded_10_0) or reloaded_10_0

		end



		local reloaded_10_1 = arg_10_1:get_simulation_time().current



		return arg_10_2 == true and arg_10_0:to_ticks(reloaded_10_1) or reloaded_10_1

	end,

	get_dead_time = function(arg_11_0, arg_11_1)

		local reloaded_11_0 = reloaded_0_0:float()

		local reloaded_11_1 = utils.net_channel().latency[0]

		local reloaded_11_2 = to_time(arg_11_0.estimated_tickbase) - reloaded_11_1 - reloaded_11_0



		return arg_11_1 == true and to_ticks(reloaded_11_2) or reloaded_11_2

	end,

	verify_records = function(arg_12_0, arg_12_1, arg_12_2)
		if arg_12_1 == nil or arg_12_1.records == nil or arg_12_1.localdata == nil then
			return
		end

		local records = arg_12_1.records
		local localdata = arg_12_1.localdata
		local newest_origin = records[1] and records[1].origin
		local allow_updates = localdata.allow_updates
		local break_distance = arg_12_0.record_break_distance or 4096

		-- The decompiled version wrote nils straight into the array while walking
		-- it with ipairs, so older records stayed allocated but unreachable.
		-- Rebuilt list, one pass, and the discontinuity test runs on every pair
		-- instead of comparing each record with the newest one: a single blink can
		-- move a player back without invalidating everything that came before it.
		local kept = { records[1] }
		local oldest = tonumber(records[1] and records[1].simulation_time) or 0
		local limit_ticks = arg_12_2

		for index = 2, #records do
			local record = records[index]
			local previous = kept[#kept]
			local simulation = record and tonumber(record.simulation_time)
			local before = previous and tonumber(previous.simulation_time)

			if record == nil or simulation == nil then
				break
			end

			-- server time already moved past this record
			if simulation <= limit_ticks then
				break
			end

			-- newest first, so every following record has to be strictly older;
			-- anything else is a discontinuity and cannot be chained
			if before ~= nil and simulation >= before then
				break
			end

			-- per-pair jump limit (64 units squared), same threshold as the break
			-- distance check the ragebot uses
			if previous ~= nil and previous.origin ~= nil and record.origin ~= nil
				and newest_origin ~= nil then
				local ok, distance = pcall(function() return previous.origin:distsqr(record.origin) end)
				if not ok or type(distance) ~= "number" or distance > break_distance then
					break
				end
			end

			kept[#kept + 1] = record
			oldest = simulation
		end

		for index = #kept + 1, #records do
			rawset(records, index, nil)
		end
		for index = 1, #kept do
			records[index] = kept[index]
		end
	end,

	on_net_update = function(arg_13_0, arg_13_1, arg_13_2, arg_13_3)

		assert(arg_13_1 ~= nil and arg_13_1.get_simulation_time ~= nil, "invalid player")



		local reloaded_13_0 = arg_13_1:get_index()

		local reloaded_13_1 = networked_origin(arg_13_1)

		local reloaded_13_2 = arg_13_1:is_alive()



		arg_13_0.data[reloaded_13_0] = arg_13_0.data[reloaded_13_0] or new_class():struct("records")({}):struct("localdata")({

			allow_updates = false,

			cycle = 0,

			last_animated_simulation = 0,

			updated_this_frame = false,

			no_entry = vector()

		})



		local reloaded_13_3 = arg_13_0.data[reloaded_13_0]

		local reloaded_13_4 = reloaded_13_3.records

		local reloaded_13_5 = reloaded_13_3.localdata

		local reloaded_13_6 = arg_13_0:get_player_time(arg_13_1)



		if reloaded_13_1 == nil then

			return

		end



		reloaded_13_5.allow_updates = reloaded_0_4.fire_callback(arg_13_1)

		reloaded_13_5.updated_this_frame = false



		if reloaded_13_5.allow_updates == false or reloaded_13_2 == false or arg_13_1:is_dormant() == true then

			-- block empty

		else

			local reloaded_13_7 = reloaded_13_4[1] and math.max(0, to_ticks(reloaded_13_4[1].simulation_time - reloaded_13_6)) or 0



			if reloaded_13_7 > 0 and reloaded_13_5.no_entry.x == 0 then

				reloaded_13_5.no_entry.y = reloaded_13_7

			elseif reloaded_13_7 <= 0 then

				reloaded_13_5.no_entry.y = 0

			end



			reloaded_13_5.cycle = reloaded_13_4[1] and math.max(0, arg_13_2 - reloaded_13_4[1].tick - 1) or 0

			reloaded_13_5.no_entry.x = reloaded_13_7

			reloaded_13_5.last_animated_simulation = reloaded_13_6



			if reloaded_13_4[1] and reloaded_13_6 <= reloaded_13_4[1].simulation_time then

				-- block empty

			else

				reloaded_13_5.updated_this_frame = true



				rawset(reloaded_13_3, "records", reloaded_0_3(reloaded_13_4, {

					tick = arg_13_2,

					shifting = math.clamp(to_ticks(reloaded_13_6) - arg_13_2 - 1, - 72, 72),

					elapsed = math.clamp(reloaded_13_4[1] and arg_13_2 - reloaded_13_4[1].tick - 1 or 0, 0, 72),

					choked = math.clamp(reloaded_13_4[1] and to_ticks(reloaded_13_6 - reloaded_13_4[1].simulation_time) - 1 or 0, 0, 72),

					origin = reloaded_13_1,

					origin_old = reloaded_13_4[1] and reloaded_13_4[1].origin or reloaded_13_1,

					simulation_time = reloaded_13_6,

					simulation_time_old = reloaded_13_4[1] and reloaded_13_4[1].simulation_time or reloaded_13_6,

					angles = arg_13_1:get_angles(),

					eye_position = arg_13_1:get_eye_position(),

					volume = {

						arg_13_1.m_vecMins,

						arg_13_1.m_vecMaxs

					}

				}))

				events.entity_update:call({

					tick = arg_13_2,

					index = reloaded_13_0,

					entity = arg_13_1

				})

			end

		end



		arg_13_0:verify_records(reloaded_13_3, arg_13_3)

	end

}):struct("output")({

	get_player_idx = function(arg_14_0, ...)

		local reloaded_14_0 = {

			...

		}



		if #reloaded_14_0 == 0 then

			local reloaded_14_1 = entity.get_local_player()



			if reloaded_14_1 == nil then

				return

			end



			return reloaded_14_1:get_index()

		end



		local reloaded_14_2 = reloaded_14_0[1]

		local reloaded_14_3 = type(reloaded_14_2)



		if reloaded_14_2 == nil or reloaded_14_3 == "nil" then

			return

		end



		if reloaded_14_3 == "userdata" and reloaded_14_2.get_index then

			return reloaded_14_2:get_index()

		end



		if reloaded_14_3 == "userdata" or reloaded_14_3 == "cdata" or reloaded_14_3 == "number" then

			local reloaded_14_4 = entity.get(reloaded_14_2)



			if reloaded_14_4 == nil then

				return

			end



			return reloaded_14_4:get_index()

		end



		return nil

	end,

	get_player_data = function(arg_15_0, ...)

		local reloaded_15_0 = arg_15_0:get_player_idx(...)



		if reloaded_15_0 == nil then

			return

		end



		local reloaded_15_1 = arg_15_0.lagrecord.data[reloaded_15_0]



		if reloaded_15_1 == nil or reloaded_15_1.localdata == nil or reloaded_15_1.records == nil then

			return

		end



		return reloaded_15_1

	end,

	get_all = function(arg_16_0, ...)

		local reloaded_16_0 = arg_16_0:get_player_data(...)



		if reloaded_16_0 == nil then

			return

		end



		return reloaded_16_0.records

	end,

	get_record = function(arg_17_0, ...)

		local reloaded_17_0 = arg_17_0:get_player_data(...)



		if reloaded_17_0 == nil then

			return

		end



		return reloaded_17_0.records[({

			...

		})[2] or 1]

	end,

	get_snapshot = function(arg_18_0, ...)

		local reloaded_18_0 = arg_18_0:get_player_data(...)



		if reloaded_18_0 == nil then

			return

		end



		local reloaded_18_1 = ({

			...

		})[2] or 1

		local reloaded_18_2 = reloaded_18_0.records[reloaded_18_1]



		if reloaded_18_2 == nil then

			return

		end



		return {

			id = reloaded_18_1,

			tick = reloaded_18_2.tick,

			updated_this_frame = reloaded_18_0.localdata.updated_this_frame,

			origin = {

				angles = reloaded_18_2.angles,

				volume = reloaded_18_2.volume,

				current = reloaded_18_2.origin,

				previous = reloaded_18_2.origin_old,

				change = reloaded_18_2.origin:distsqr(reloaded_18_2.origin_old)

			},

			simulation_time = {

				animated = reloaded_18_0.localdata.last_animated_simulation,

				current = reloaded_18_2.simulation_time,

				previous = reloaded_18_2.simulation_time_old,

				change = reloaded_18_2.simulation_time - reloaded_18_2.simulation_time_old

			},

			command = {

				elapsed = reloaded_18_2.elapsed,

				choke = reloaded_18_2.choked,

				cycle = reloaded_18_0.localdata.cycle,

				shifting = reloaded_18_2.shifting,

				no_entry = reloaded_18_0.localdata.no_entry

			}

		}, reloaded_18_2

	end,

	get_server_time = function(arg_19_0, ...)

		return arg_19_0.lagrecord:get_server_time(...)

	end

})



events.level_init:set(function()

	reloaded_0_5.lagrecord:purge()

end)

events.createmove:set(function(arg_21_0)

	reloaded_0_5.lagrecord:track_time(arg_21_0)

end)

events.net_update_end:set(function()

	local reloaded_22_0 = reloaded_0_5.lagrecord

	local reloaded_22_1 = entity.get_local_player()

	local reloaded_22_2 = reloaded_22_0:get_server_time(true)

	local reloaded_22_3 = reloaded_22_0:get_dead_time(false)



	if reloaded_22_1 == nil or globals.is_in_game == false then

		reloaded_22_0:purge()



		return

	end



	if reloaded_22_1:is_alive() == false then

		reloaded_22_0.estimated_tickbase = globals.client_tick + globals.clock_offset

	end



	entity.get_players(false, true, function(arg_23_0)

		reloaded_22_0:on_net_update(arg_23_0, reloaded_22_2, reloaded_22_3)

	end)

end)



local reloaded_0_6 = {

	set_update_callback = function(...)

		return reloaded_0_4.register(...)

	end,

	unset_update_callback = function(...)

		return reloaded_0_4.unregister(...)

	end,

	get_player_data = function(...)

		return reloaded_0_5.output:get_player_data(...)

	end,

	get_all = function(...)

		return reloaded_0_5.output:get_all(...)

	end,

	get_record = function(...)

		return reloaded_0_5.output:get_record(...)

	end,

	get_snapshot = function(...)

		return reloaded_0_5.output:get_snapshot(...)

	end,

	get_server_time = function(...)

		return reloaded_0_5.output:get_server_time(...)

	end

}



local function reloaded_0_7()

	return bit.lshift(utils.random_int(65535, math.huge), 64)

end



local reloaded_0_8

local reloaded_0_9 = reloaded_0_7



events.render:set(function()

	reloaded_0_9 = reloaded_0_7()

end)



-- ======================================================================
-- Loader edition: plain module table instead of the locking metatable, plus the
-- selection / interpolation helpers the animation fix and backtrack need.
-- ======================================================================
local M = {
    version = 2,
}

-- raw access to the tracker (get_record / get_snapshot / get_all / ...)
M.api = reloaded_0_6

M.config = {
    -- records older than this many ticks are treated as expired
    max_unlag_ticks = nil,
    -- reject a record whose origin is further than this from the previous one
    max_origin_jump = 4096,
    -- 'newest' | 'closest' | 'crosshair' | 'hybrid' | 'oldest'
    policy = 'newest',
    -- seconds of tolerance when matching a record against the corrected clock
    time_tolerance = 0.2,
    -- extra interpolation time counted into that correction
    interpolation_time = 0,

    -- ------------------------------------------------------------------
    -- knife / taser
    --
    -- Knife and taser shots are the two places where the deepest record in the
    -- window is worth more than the freshest one: both weapons only work inside
    -- a very short reach, so the further back the record the more of the
    -- target's movement it covers. 'max_backtrack' takes the oldest record the
    -- server still accepts instead of the best looking one. CS:GO resolves
    -- melee/taser traces without the bullet rewind, so this only pays off while
    -- the target is still where the record says - the reach test below is what
    -- keeps a stale record from turning into a whiff.
    weapon_policy = 'max_backtrack',
    -- how far the melee/taser trace can actually reach, in units. These are the
    -- CS:GO numbers: the knife stab trace is 48 units long, the taser hits at
    -- 230 and stops doing damage above it.
    melee_reach = { knife = 48, taser = 230 },
    -- a record has to be inside this fraction of the reach, so a target that
    -- walks away after the record was taken cannot turn the shot into a whiff
    melee_reach_margin = 0.8,
    -- m_vecOrigin sits at the feet; the traces go to the body, so the reach
    -- test measures against a point this far above the recorded origin
    melee_body_offset = 64,
    -- keep this many ticks of slack at the end of the unlag window: the very
    -- oldest record is the one the server is most likely to reject
    melee_window_margin_ticks = 2,
    -- require the record to match the corrected clock as well (skeet's
    -- record_time_valid). Off by default: the whole point of this policy is to
    -- deviate from the clock, and time_valid rejects exactly that deviation.
    melee_require_time_valid = false,

    -- ------------------------------------------------------------------
    -- brick / defensive / prediction
    --
    -- A brick record is a duplicate snapshot: the simulation did not advance,
    -- so the model and the server disagree and a shot at it is a mismatch.
    -- Never shoot one, wait for the next update instead.
    allow_prediction = true,
    -- skeet's default branch of prediction_limit(): seven ticks of forward
    -- movement is what the extrapolated record is allowed to cover
    prediction_limit = 7,
    -- DefensiveGuard window: while the guard is suspicious the target is not
    -- shot for this many receive ticks after the backwards update
    defensive_window_ticks = 16,
    -- hittability: lower score wins, these are the weights of the parts
    hittable_weights = {
        age = 1.0,   -- older record
        speed = 2.0, -- moving target: hitboxes are guessed, safe points wobble
        drift = 1.0, -- distance from the freshest record
        flick = 3.0, -- model snapped more than 30 degrees in two ticks
        edge = 1.0,  -- record sits near the end of the unlag window
    },
    -- only records that pass record_time_valid are candidates
    hittable_require_time_valid = true,
    -- from this fraction of the unlag window the edge penalty starts
    hittable_edge_fraction = 0.8,
    -- drift above this many units starts to count against a record
    drift_scale = 128,
}

-- ------------------------------------------------------------------ helpers
local function clamp(value, low, high)
    if value < low then return low end
    if value > high then return high end
    return value
end

local function tick_rate()
    local interval = tonumber(globals and globals.tickinterval) or 0
    if interval <= 0 then return 64 end
    return math.floor(1 / interval + 0.5)
end

local function max_unlag_ticks()
    if M.config.max_unlag_ticks then
        return M.config.max_unlag_ticks
    end
    local seconds = 1
    local ok, value = pcall(function() return reloaded_0_0:float() end)
    if ok and tonumber(value) then
        seconds = tonumber(value)
    end
    return math.max(1, math.floor(seconds * tick_rate() + 0.5))
end

-- ------------------------------------------------------------------ clock
-- Records store `simulation_time` in seconds: the tracker fills it from
-- get_player_time(), which returns to_time(tickbase). Every comparison below
-- therefore converts first - mixing the two units made the expiry test say
-- "expired" for every record the moment the round was a few minutes old.
local function tick_interval()
    local interval = tonumber(globals and globals.tickinterval) or 0
    if interval <= 0 then
        return 1 / tick_rate()
    end
    return interval
end

local function seconds_to_ticks(seconds)
    local ok, ticks = pcall(to_ticks, seconds)
    if ok and tonumber(ticks) then
        return tonumber(ticks)
    end
    return seconds / tick_interval()
end

local function ticks_to_seconds(ticks)
    local ok, seconds = pcall(to_time, ticks)
    if ok and tonumber(seconds) then
        return tonumber(seconds)
    end
    return ticks * tick_interval()
end

-- simulation time of a record, in ticks
function M.simulation_ticks(record)
    local simulation = tonumber(record and record.simulation_time)
    if simulation == nil then
        return nil
    end
    return seconds_to_ticks(simulation)
end

-- current server time in seconds, same clock the records are stored in
function M.server_seconds()
    return ticks_to_seconds(M.server_ticks())
end

-- current server time in ticks, straight from the tracker
function M.server_ticks()
    local ok, value = pcall(function() return M.api.get_server_time(true) end)
    if ok and tonumber(value) then
        return tonumber(value)
    end
    return tonumber(globals and globals.client_tick) or 0
end

-- newest-first array of records for a player, or an empty table
function M.records(player)
    if player == nil then return {} end
    local ok, data = pcall(function() return M.api.get_player_data(player) end)
    if not ok or type(data) ~= 'table' or type(data.records) ~= 'table' then
        return {}
    end
    return data.records
end

function M.local_data(player)
    if player == nil then return nil end
    local ok, data = pcall(function() return M.api.get_player_data(player) end)
    if not ok or type(data) ~= 'table' then return nil end
    return data.localdata
end

-- a record stops being shootable once the server has already moved past the
-- point where the lag compensation window ends
function M.expired(record, now_ticks)
    if record == nil then
        return true
    end
    local simulation = M.simulation_ticks(record)
    if simulation == nil then
        return true
    end
    local now = now_ticks or M.server_ticks()
    return (now - simulation) > max_unlag_ticks()
end

function M.teleported(record, previous)
    if record == nil or previous == nil then return false end
    local current = record.origin
    local old = previous.origin
    if current == nil or old == nil or current.distsqr == nil then return false end
    local ok, distance = pcall(function() return current:distsqr(old) end)
    if not ok or type(distance) ~= 'number' then return false end
    local limit = M.config.max_origin_jump or 4096
    return distance > limit
end

-- ------------------------------------------------------------------ validity
-- The rules below follow the reversed skeet lag compensation (record_validity /
-- history): a record is only usable when its simulation time sits inside the
-- unlag window, matches the corrected clock, and every pair above it in the ring
-- is contiguous. Records that fail are never shot, they are skipped.

local function finite(value)
    return type(value) == 'number' and value == value and value ~= math.huge and value ~= - math.huge
end

local function latency_seconds()
    local ok, channel = pcall(function() return utils.net_channel() end)
    if not ok or channel == nil then return 0 end
    local ok_latency, latency = pcall(function() return channel.latency[0] end)
    if ok_latency and finite(latency) then return latency end
    return 0
end

-- Tick window the server still accepts shots for, in ticks and seconds.
function M.time_window()
    local interval = tonumber(globals and globals.tickinterval) or 0.015625
    local maximum = max_unlag_ticks()
    return {
        interval = interval,
        clock = M.server_ticks(),
        maximum_ticks = maximum,
        maximum_seconds = maximum * interval,
    }
end

-- skeet's record_time_valid: |(now - simulation) - clamp(latency + interp, 0, unlag)|
-- has to stay under 0.2s, and the sample itself has to sit inside
-- [clock - unlag, clock + one tick].
function M.time_valid(record, window)
    if record == nil then return false end
    local simulation = tonumber(record.simulation_time)
    local origin = record.origin
    if not finite(simulation) or origin == nil or not finite(origin.x)
        or not finite(origin.y) or not finite(origin.z) then
        return false
    end

    local w = window or M.time_window()
    local maximum = w.maximum_seconds
    local correction = clamp(latency_seconds() + (tonumber(M.config.interpolation_time) or 0), 0, maximum)
    local now_seconds = w.clock * w.interval

    if math.abs((now_seconds - simulation) - correction) > (M.config.time_tolerance or 0.2) then
        return false
    end

    return simulation >= now_seconds - maximum and simulation <= now_seconds + w.interval
end

-- skeet's record_shootable, without the native flags we do not have: finite
-- angles/duck and a choke count that can actually come from fake lag.
function M.shootable(record)
    if record == nil or record.origin == nil then return false end
    if not finite(record.origin.x) or not finite(record.origin.y) or not finite(record.origin.z) then
        return false
    end
    if not finite(tonumber(record.simulation_time)) then return false end
    local choked = tonumber(record.choked)
    if choked ~= nil and (choked < 0 or choked > 72) then return false end
    return true
end

function M.valid(record, window)
    return M.shootable(record) and M.time_valid(record, window)
end

-- Number of records from the newest one downwards that can be chained without a
-- discontinuity (monotonic simulation times, no >64 unit jump between a pair).
function M.contiguous(records)
    records = records or {}
    if #records == 0 then return 0 end
    local break_distance = M.config.max_origin_jump or 4096
    local contiguous = 1

    for index = 2, #records do
        local newer = records[index - 1]
        local older = records[index]
        local newer_sim = tonumber(newer and newer.simulation_time)
        local older_sim = tonumber(older and older.simulation_time)
        if newer_sim == nil or older_sim == nil or newer_sim <= older_sim then
            break
        end
        if newer.origin ~= nil and older.origin ~= nil then
            local ok, distance = pcall(function() return newer.origin:distsqr(older.origin) end)
            if not ok or not finite(distance) or distance > break_distance then
                break
            end
        end
        contiguous = contiguous + 1
    end

    return contiguous
end

-- skeet's choose_history_record: the record that was the newest one at the
-- requested tick, i.e. the first record whose tick is not above it.
function M.select_window(player, requested_tick)
    local records = M.records(player)
    local limit = math.min(#records, M.contiguous(records))
    if limit == 0 or requested_tick == nil then return nil end

    local window = M.time_window()
    local chosen, chosen_index = nil, nil

    for index = 1, limit do
        local record = records[index]
        if M.shootable(record) then
            chosen, chosen_index = record, index
            local tick = tonumber(record.tick)
            if tick == nil or tick <= requested_tick then
                break
            end
        end
    end

    if chosen ~= nil and M.time_valid(chosen, window) then
        return chosen, chosen_index
    end
    return nil
end

-- ------------------------------------------------------------------ scoring
local function forward_from_angles(angles)
    local pitch = math.rad(tonumber(angles[1]) or 0)
    local yaw = math.rad(tonumber(angles[2]) or 0)
    local cos_pitch = math.cos(pitch)
    return {
        x = math.cos(yaw) * cos_pitch,
        y = math.sin(yaw) * cos_pitch,
        z = -math.sin(pitch),
    }
end

local function eye_and_forward()
    local local_player = entity.get_local_player()
    if local_player == nil or not local_player:is_alive() then
        return nil, nil
    end
    local ok_eye, eye = pcall(function() return local_player:get_eye_position() end)
    if not ok_eye or eye == nil then return nil, nil end
    local angles = nil
    local ok_angles, view = pcall(function() return local_player:get_view_angles() end)
    if ok_angles and type(view) == 'table' then
        angles = view
    elseif type(globals) == 'table' and type(globals.view_angles) == 'table' then
        angles = globals.view_angles
    end
    if angles == nil then return eye, nil end
    return eye, forward_from_angles(angles)
end

-- ---------------------------------------------------------- knife / taser
-- Item definitions, straight from the game: 31 is weapon_taser, the rest are
-- knives - the two default knives plus every knife family the inventory can
-- hand out. Anything else is "not melee" and keeps the normal policy.
local TASER_WEAPON_INDEX = 31
local KNIFE_WEAPON_INDICES = {
    [42] = true,  -- weapon_knife
    [59] = true,  -- weapon_knife_t
    [500] = true, -- bayonet
    [503] = true, -- classic knife
    [505] = true, -- flip knife
    [506] = true, -- gut knife
    [507] = true, -- karambit
    [508] = true, -- m9 bayonet
    [509] = true, -- huntsman
    [512] = true, -- falchion
    [514] = true, -- bowie
    [515] = true, -- butterfly
    [516] = true, -- shadow daggers
    [517] = true, -- paracord
    [518] = true, -- survival
    [519] = true, -- ursus
    [520] = true, -- navaja
    [521] = true, -- nomad
    [522] = true, -- stiletto
    [523] = true, -- talon
    [525] = true, -- skeleton
}

local function active_weapon_index()
    local ok_player, player = pcall(entity.get_local_player)
    if not ok_player or player == nil then
        return nil
    end
    local ok_weapon, weapon = pcall(function() return player:get_player_weapon() end)
    if not ok_weapon or weapon == nil then
        return nil
    end
    local ok_index, index = pcall(function() return weapon:get_weapon_index() end)
    if not ok_index then
        return nil
    end
    return tonumber(index)
end

-- 'knife' | 'taser' | nil for the weapon in hand right now
function M.weapon_kind()
    local index = active_weapon_index()
    if index == nil then
        return nil
    end
    if index == TASER_WEAPON_INDEX then
        return 'taser'
    end
    if KNIFE_WEAPON_INDICES[index] then
        return 'knife'
    end
    return nil
end

-- usable reach in units for that kind, margin already applied
function M.melee_reach(kind)
    if kind == nil then
        return nil
    end
    local table_reach = M.config.melee_reach or {}
    local base = tonumber(table_reach[kind])
    if base == nil then
        return nil
    end
    local margin = tonumber(M.config.melee_reach_margin) or 1
    if margin <= 0 or margin > 1 then
        margin = 1
    end
    return base * margin
end

-- Distance from the eye to the body the record describes, so a record can be
-- rejected before the trace even happens. Returns `ok, distance, reach`.
function M.within_reach(record, kind, eye)
    local reach = M.melee_reach(kind)
    if reach == nil then
        return true
    end
    local origin = record and record.origin
    if origin == nil then
        return false
    end
    local x, y = tonumber(origin.x), tonumber(origin.y)
    local z = tonumber(origin.z)
    if x == nil or y == nil or z == nil then
        return false
    end

    local offset = tonumber(M.config.melee_body_offset) or 64
    z = z + offset

    local ex, ey, ez = nil, nil, nil
    if eye ~= nil then
        ex, ey, ez = tonumber(eye.x), tonumber(eye.y), tonumber(eye.z)
    end
    if ex == nil or ey == nil or ez == nil then
        local ok_eye, local_eye = pcall(function()
            local player = entity.get_local_player()
            return player and player:get_eye_position()
        end)
        if not ok_eye or local_eye == nil then
            return true
        end
        ex, ey, ez = tonumber(local_eye.x), tonumber(local_eye.y), tonumber(local_eye.z)
    end
    if ex == nil or ey == nil or ez == nil then
        return true
    end

    local dx, dy, dz = x - ex, y - ey, z - ez
    local distance = math.sqrt(dx * dx + dy * dy + dz * dz)
    return distance <= reach, distance, reach
end

-- Oldest record the server will still accept. This is the "increase the
-- backtrack on knife/taser" policy: everything in the contiguous part of the
-- ring is a candidate, the deepest one that is still inside the unlag window
-- and still inside the weapon's reach wins. Records that are expired, chained
-- behind a blink, or out of reach are skipped instead of being shot at.
function M.select_melee(player, options)
    local opts = options or {}
    local kind = opts.weapon or M.weapon_kind()
    if kind == nil then
        return M.select(player, opts)
    end
    return M.select(player, {
        mode = 'oldest',
        weapon = kind,
        skip_first = opts.skip_first,
        max_age_ticks = opts.max_age_ticks,
    })
end

-- Live statistics, so a script can print what the policy is actually doing.
M.melee_stats = {
    selected = 0,
    reach_rejected = 0,
    window_rejected = 0,
    age_ticks = 0,
}

-- defined further down, next to the scoring helpers
local age_penalty

-- ======================================================================
-- Brick lag compensation, defensive guard and forward prediction
--
-- Ported from the reversed skeet lag compensation:
--   * brick flag          - lagcomp/history.cpp publish_record_flags + the bit
--                           `initial_history_update_flags` sets when the update
--                           did not advance the simulation (update_timing.cpp),
--   * record_shootable    - lagcomp/record_validity.hpp (brick 0x200 reject),
--   * record_precedes_discontinuity - same file,
--   * DefensiveGuard      - lagcomp/defensive_guard.hpp (double tap released /
--                           defensive peek: simulation time jumps backwards),
--   * plan_history_extrapolation - lagcomp/history.cpp, and the movement
--                           `advance()` used by history_alternative.cpp.
-- A brick record is a duplicate snapshot for a receive tick we already have:
-- the model did not move, the server did not move, and aiming at it is a
-- mismatch in the making. A defensive jump is the opposite: the target really
-- teleported forward, so every record below it is stale and the only options
-- are to wait for a fresh record or to predict where it is now.
-- ======================================================================

-- planar speed of a record in units per second, from its own origin pair
function M.velocity(record)
    local origin = record and record.origin
    local old = record and record.origin_old
    if origin == nil or old == nil then
        return nil
    end
    local current = M.simulation_ticks(record)
    local previous = tonumber(record.simulation_time_old)
    if current == nil or previous == nil then
        return nil
    end
    local span = current - seconds_to_ticks(previous)
    if span < 1 then
        span = 1
    end
    local x = tonumber(origin.x)
    local y = tonumber(origin.y)
    local z = tonumber(origin.z)
    local ox = tonumber(old.x)
    local oy = tonumber(old.y)
    local oz = tonumber(old.z)
    if x == nil or y == nil or z == nil or ox == nil or oy == nil or oz == nil then
        return nil
    end
    local vx = (x - ox) / span
    local vy = (y - oy) / span
    local vz = (z - oz) / span
    return vx, vy, vz, math.sqrt(vx * vx + vy * vy), math.sqrt(vx * vx + vy * vy + vz * vz)
end

-- A brick is a record captured from an update that did not advance the
-- simulation: same receive tick as the newer record, or a simulation time that
-- is not strictly newer. Never shoot it.
function M.brick(record, newer)
    if record == nil then
        return true
    end
    local current = M.simulation_ticks(record)
    if current == nil then
        return true
    end
    local record_tick = tonumber(record.tick)
    if newer ~= nil then
        local newer_simulation = M.simulation_ticks(newer)
        if newer_simulation ~= nil and current >= newer_simulation then
            return true
        end
        local newer_tick = tonumber(newer.tick)
        if record_tick ~= nil and newer_tick ~= nil and record_tick == newer_tick then
            return true
        end
    end
    return false
end

-- skeet's record_precedes_discontinuity: walking from the newest record down to
-- the requested one, any brick, any non-monotonic simulation time or any jump
-- above 4096 units squared invalidates the whole chain below it.
function M.precedes_discontinuity(records, index)
    records = records or {}
    if index == nil or index < 1 then
        return true
    end
    for age = 2, index do
        local newer = records[age - 1]
        local older = records[age]
        if newer == nil or older == nil then
            return true
        end
        if M.brick(older, newer) then
            return true
        end
        if older.origin ~= nil and newer.origin ~= nil then
            local ok, distance = pcall(function() return newer.origin:distsqr(older.origin) end)
            if not ok or not finite(distance) then
                return true
            end
            if distance > (M.config.max_origin_jump or 4096) then
                return true
            end
        end
    end
    return false
end

-- ------------------------------------------------------------ defensive
-- DefensiveGuard. A backwards simulation time is a suspicion; it clears only
-- after two forward advances, and while it holds the target must not be shot.
local defensive_state = {}
local defensive_observed = {}

local function player_key(player)
    local ok, index = pcall(function() return player:get_index() end)
    if ok and tonumber(index) ~= nil then
        return tonumber(index)
    end
    return tostring(player)
end

function M.defensive_state(player)
    return defensive_state[player_key(player)]
end

local function defensive_observe(player, record)
    local key = player_key(player)
    local state = defensive_state[key]
    if state == nil then
        state = {
            last_time = 0,
            last_receive = 0,
            advances = 0,
            initialized = false,
            suspicious = false,
        }
        defensive_state[key] = state
    end

    if record == nil then
        state.initialized = false
        state.suspicious = false
        state.advances = 0
        return state
    end

    local time = tonumber(record.simulation_time)
    local receive = tonumber(record.tick)
    local interval = tick_interval()
    if time == nil or receive == nil or interval <= 0 then
        state.initialized = false
        state.suspicious = false
        return state
    end

    if not state.initialized or receive < state.last_receive then
        state.initialized = true
        state.suspicious = false
        state.advances = 0
        state.last_time = time
        state.last_receive = receive
        return state
    end

    local delta = time - state.last_time
    if delta < -interval * 0.5 then
        state.suspicious = true
        state.advances = 0
        state.last_receive = receive
    elseif delta > interval * 0.5 and state.suspicious then
        state.advances = state.advances + 1
        if state.advances >= 2 then
            state.suspicious = false
        end
    end
    state.last_time = time
    return state
end

-- true while the guard blocks shots at that target, plus how many ticks of the
-- 16 tick window are left
function M.defensive_block(player)
    local state = defensive_state[player_key(player)]
    if state == nil or not state.suspicious then
        return false, 0
    end
    local records = M.records(player)
    local receive = records[1] and tonumber(records[1].tick) or nil
    if receive == nil then
        return false, 0
    end
    local window = tonumber(M.config.defensive_window_ticks) or 16
    local elapsed = receive - state.last_receive
    if elapsed < 0 or elapsed > window then
        return false, 0
    end
    local remaining = window - elapsed
    if remaining < 1 then
        remaining = 1
    end
    return true, remaining
end

-- observe once per new receive tick so repeated calls in one frame cannot
-- advance the state machine twice
local function observe_player(player, records)
    local newest = records[1]
    if newest == nil then
        return
    end
    local key = player_key(player)
    local tick = tonumber(newest.tick)
    if tick ~= nil and defensive_observed[key] == tick then
        return
    end
    defensive_observed[key] = tick
    defensive_observe(player, newest)
end

-- ------------------------------------------------------------ prediction
-- plan_history_extrapolation, restricted to what a record ring can tell us:
-- the newest pair has to be continuous, the discontinuity has to sit further
-- back (previous -> third), the target must not be speeding up by more than
-- 50 u/s, and the gap is capped by the prediction limit (7 in skeet's default
-- branch).
function M.extrapolation_plan(records, options)
    local opts = options or {}
    records = records or {}
    if #records < 2 then
        return nil
    end
    local limit = tonumber(opts.prediction_limit or M.config.prediction_limit) or 7
    if limit < 1 then
        return nil
    end

    local newest = records[1]
    local previous = records[2]
    if newest == nil or previous == nil or M.brick(newest, nil) then
        return nil
    end

    local function squared(a, b)
        if a == nil or b == nil then
            return nil
        end
        local ok, distance = pcall(function() return a:distsqr(b) end)
        if not ok or not finite(distance) then
            return nil
        end
        return distance
    end

    local first, second = newest, previous
    local gap_pair = squared(newest.origin, previous.origin)
    if gap_pair == nil then
        return nil
    end

    if not (gap_pair > 4096) then
        if #records < 3 or M.brick(previous, nil) then
            return nil
        end
        local third = records[3]
        local back_pair = squared(previous.origin, third and third.origin)
        if back_pair == nil or not (back_pair > 4096) then
            return nil
        end
        local _, _, _, speed_a = M.velocity(newest)
        local _, _, _, speed_b = M.velocity(previous)
        if speed_a ~= nil and speed_b ~= nil and (speed_b - speed_a) > 50 / 64 then
            return nil
        end
        first, second = previous, third
    end

    local first_tick = M.simulation_ticks(first)
    local second_tick = M.simulation_ticks(second)
    if first_tick == nil or second_tick == nil then
        return nil
    end
    local gap = first_tick - second_tick
    if gap < 1 then
        gap = 1
    elseif gap > limit then
        gap = limit
    end

    return { ticks = gap, first = first, second = second, latest = newest }
end

-- Where the target is now, moved forward from its own velocity. `advance()` in
-- skeet is plain origin + velocity * time; the velocity comes from the record
-- pair so a brick record cannot poison it.
function M.extrapolate_origin(records, options)
    local plan = M.extrapolation_plan(records, options)
    if plan == nil then
        return nil
    end
    local origin = plan.latest.origin
    local vx, vy, vz = M.velocity(plan.first)
    if vx == nil then
        local a = plan.first.origin
        local b = plan.second.origin
        local span = (M.simulation_ticks(plan.first) or 0) - (M.simulation_ticks(plan.second) or 0)
        if span < 1 then
            span = 1
        end
        vx = (tonumber(a.x) - tonumber(b.x)) / span
        vy = (tonumber(a.y) - tonumber(b.y)) / span
        vz = (tonumber(a.z) - tonumber(b.z)) / span
    end
    return {
        x = (tonumber(origin.x) or 0) + vx * plan.ticks,
        y = (tonumber(origin.y) or 0) + vy * plan.ticks,
        z = (tonumber(origin.z) or 0) + vz * plan.ticks,
        ticks = plan.ticks,
        predicted = true,
    }
end

-- ------------------------------------------------------------ hittability
-- Everything below is a heuristic on top of the ported rules: among the records
-- that are legal to shoot, prefer the one that is easiest to land on - close to
-- where the server has the target, on a settled model, away from the edge of
-- the window, without a fake flick. That is the "safe point friendly" record:
-- the hitboxes we animate and the position the server resolves agree.
local function flick_now(record, newer)
    if record == nil or newer == nil then
        return false
    end
    local first = record.angles and tonumber(record.angles[2])
    local second = newer.angles and tonumber(newer.angles[2])
    if first == nil or second == nil then
        return false
    end
    local gap = (M.simulation_ticks(newer) or 0) - (M.simulation_ticks(record) or 0)
    if gap < 0 or gap > 2 then
        return false
    end
    local delta = math.fmod(first - second, 360)
    if delta > 180 then
        delta = delta - 360
    elseif delta < -180 then
        delta = delta + 360
    end
    return math.abs(delta) > 30
end

-- lower is better; also returns the parts so a script can print them
function M.hittable_score(record, newer, now)
    local weights = M.config.hittable_weights or {}
    local parts = { age = 0, speed = 0, drift = 0, flick = 0, edge = 0 }

    parts.age = age_penalty(record, now)

    local _, _, _, planar = M.velocity(record)
    if planar ~= nil then
        parts.speed = planar / (250 * tick_interval())
    end

    local reference = newer and newer.origin or nil
    if reference ~= nil and record.origin ~= nil then
        local ok, distance = pcall(function() return record.origin:distsqr(reference) end)
        if ok and finite(distance) then
            parts.drift = math.sqrt(distance) / (tonumber(M.config.drift_scale) or 128)
        end
    end

    if flick_now(record, newer) then
        parts.flick = 1
    end

    local age = M.age_ticks(record, now) or 0
    local maximum = max_unlag_ticks()
    local edge = (tonumber(M.config.hittable_edge_fraction) or 0.8) * maximum
    if age > edge then
        parts.edge = (age - edge) / math.max(1, maximum - edge)
    end

    local score = 0
    for name, part in pairs(parts) do
        local weight = tonumber(weights[name])
        if weight == nil then
            weight = 1
        end
        score = score + part * weight
    end

    return score, parts
end

-- Picks the record that is easiest to hit among the legal ones. Returns
-- `record, index, info` or nil when nothing is usable.
function M.select_hittable(player, options)
    local opts = options or {}
    local records = M.records(player)
    if #records == 0 then
        return nil
    end

    local now = M.server_ticks()
    local window = M.time_window()
    local chain = math.min(#records, M.contiguous(records))

    local best, best_index, best_score, best_parts = nil, nil, nil, nil
    for index = 1, chain do
        local record = records[index]
        local newer = index > 1 and records[index - 1] or nil
        local usable = record ~= nil
            and not M.expired(record, now)
            and M.shootable(record)
        if usable and M.brick(record, newer) then
            usable = false
            M.hittable_stats.brick_rejected = M.hittable_stats.brick_rejected + 1
        end
        if usable and M.precedes_discontinuity(records, index) then
            usable = false
            M.hittable_stats.discontinuity_rejected = M.hittable_stats.discontinuity_rejected + 1
        end

        if usable and opts.skip_first and index == 1 then
            usable = false
        end
        if usable and (M.config.hittable_require_time_valid ~= false) and not M.time_valid(record, window) then
            usable = false
            M.hittable_stats.time_rejected = M.hittable_stats.time_rejected + 1
        end

        if usable then
            local value, parts = M.hittable_score(record, newer, now)
            if best == nil or value < best_score then
                best, best_index, best_score, best_parts = record, index, value, parts
            end
        end
    end

    if best == nil then
        return nil
    end

    M.hittable_stats.selected = M.hittable_stats.selected + 1

    return best, best_index, {
        score = best_score,
        parts = best_parts,
        age_ticks = M.age_ticks(best, now) or 0,
        risk = clamp(best_score / 4, 0, 1),
        predicted = false,
    }
end

-- The decision a per-target aim script wants:
--   { action = 'shoot',   record, id, origin, score, risk, reason = 'ok' }
--   { action = 'predict', origin, ticks, record, reason = 'stale' }
--   { action = 'delay',   wait_ticks, reason = 'defensive'|'no_record' }
function M.plan(player, options)
    local opts = options or {}
    local records = M.records(player)
    if #records == 0 then
        return { action = 'delay', wait_ticks = 1, reason = 'no_record' }
    end

    observe_player(player, records)

    if opts.ignore_defensive ~= true then
        local blocked, wait = M.defensive_block(player)
        if blocked then
            M.hittable_stats.delayed = M.hittable_stats.delayed + 1
            return { action = 'delay', wait_ticks = wait, reason = 'defensive' }
        end
    end

    local record, index, info = M.select_hittable(player, opts)
    if record ~= nil then
        return {
            action = 'shoot',
            record = record,
            id = index,
            origin = record.origin,
            score = info.score,
            risk = info.risk,
            age_ticks = info.age_ticks,
            parts = info.parts,
            reason = 'ok',
        }
    end

    if opts.allow_prediction ~= false and M.config.allow_prediction ~= false then
        local origin = M.extrapolate_origin(records, opts)
        if origin ~= nil then
            M.hittable_stats.predicted = M.hittable_stats.predicted + 1
            return {
                action = 'predict',
                origin = origin,
                ticks = origin.ticks,
                record = records[1],
                reason = 'stale',
            }
        end
    end

    -- nothing legal and nothing predictable: the brick teleport has to land
    -- first, which is one network update away
    M.hittable_stats.delayed = M.hittable_stats.delayed + 1
    return { action = 'delay', wait_ticks = 1, reason = 'no_record' }
end

M.hittable_stats = {
    selected = 0,
    brick_rejected = 0,
    discontinuity_rejected = 0,
    time_rejected = 0,
    predicted = 0,
    delayed = 0,
}


function age_penalty(record, now)
    local simulation = M.simulation_ticks(record)
    if simulation == nil then
        return 1
    end
    local age = math.max(0, (now or M.server_ticks()) - simulation)
    return age / math.max(1, max_unlag_ticks())
end

-- age of a record in ticks, 0 == the record the server just sent us
function M.age_ticks(record, now_ticks)
    local simulation = M.simulation_ticks(record)
    if simulation == nil then
        return nil
    end
    return math.max(0, (now_ticks or M.server_ticks()) - simulation)
end

-- Lower is better. `mode` overrides M.config.policy for a single call.
local function score(record, mode, eye, forward, now)
    if mode == 'crosshair' and eye and forward then
        local dx = (record.origin.x or 0) - eye.x
        local dy = (record.origin.y or 0) - eye.y
        local dz = (record.origin.z or 0) - eye.z
        local length = math.sqrt(dx * dx + dy * dy + dz * dz)
        if length <= 0.001 then return -1 end
        local dot = (dx * forward.x + dy * forward.y + dz * forward.z) / length
        -- dot 1.0 == dead on the crosshair
        return 1.0 - dot
    end
    if mode == 'hybrid' then
        -- crosshair angle first, staleness second: a record that is one tick old
        -- and slightly off beats a two-second old perfect one every time
        local angle = 0
        if eye and forward then
            local dx = (record.origin.x or 0) - eye.x
            local dy = (record.origin.y or 0) - eye.y
            local dz = (record.origin.z or 0) - eye.z
            local length = math.sqrt(dx * dx + dy * dy + dz * dz)
            if length > 0.001 then
                angle = 1.0 - (dx * forward.x + dy * forward.y + dz * forward.z) / length
            end
        end
        return angle * 4.0 + age_penalty(record, now)
    end
    if mode == 'closest' and eye then
        local dx = (record.origin.x or 0) - eye.x
        local dy = (record.origin.y or 0) - eye.y
        local dz = (record.origin.z or 0) - eye.z
        return math.sqrt(dx * dx + dy * dy + dz * dz)
    end
    return 0
end

-- Picks the record the ragebot should shoot. Only the contiguous part of the
-- ring is considered, and only records that pass the shootable sanity checks.
-- Returns `record, index` or nil when nothing usable is around.
function M.select(player, options)
    if player == nil then return nil end
    local opts = options or {}
    local mode = opts.mode or M.config.policy or 'newest'
    local records = M.records(player)
    if #records == 0 then return nil end

    local now = M.server_ticks()
    local eye, forward = nil, nil
    if mode ~= 'newest' then
        eye, forward = eye_and_forward()
    end

    -- 'oldest' walks the same contiguous chain as the other modes but keeps the
    -- deepest record instead of the best looking one, and it is the only mode
    -- that applies the weapon reach test.
    local oldest_mode = mode == 'oldest'
    local reach_kind = opts.weapon
    local max_age = nil
    if oldest_mode then
        local margin = tonumber(M.config.melee_window_margin_ticks) or 0
        max_age = math.max(1, max_unlag_ticks() - margin)
    end
    if opts.max_age_ticks ~= nil then
        max_age = tonumber(opts.max_age_ticks)
    end

    local best, best_index, best_score = nil, nil, nil
    local previous = nil
    local chain = math.min(#records, M.contiguous(records))
    local window = M.time_window()
    for index = 1, chain do
        local record = records[index]
        local usable = record ~= nil
            and not M.expired(record, now)
            and not M.teleported(record, previous)
            and M.shootable(record)
        if usable and opts.skip_first and index == 1 then
            usable = false
        end

        if usable and oldest_mode then
            local age = M.age_ticks(record, now)
            if age == nil then
                usable = false
            elseif max_age ~= nil and age > max_age then
                -- too deep: the server is likely to reject the rewind
                usable = false
                M.melee_stats.window_rejected = M.melee_stats.window_rejected + 1
            elseif M.config.melee_require_time_valid and not M.time_valid(record, window) then
                usable = false
            end
        end

        if usable and reach_kind ~= nil then
            local inside = M.within_reach(record, reach_kind, eye)
            if not inside then
                usable = false
                M.melee_stats.reach_rejected = M.melee_stats.reach_rejected + 1
            end
        end

        if usable then
            local value
            if oldest_mode then
                -- age_penalty is lower for fresher records, so negate it: the
                -- deepest record in the window wins
                value = -age_penalty(record, now)
            else
                value = score(record, mode, eye, forward, now)
            end
            if best == nil or value < best_score then
                best, best_index, best_score = record, index, value
            end
        end
        previous = record
    end

    if best ~= nil and oldest_mode then
        M.melee_stats.selected = M.melee_stats.selected + 1
        M.melee_stats.age_ticks = M.age_ticks(best, now) or 0
    end

    return best, best_index
end

-- Everything the animation fix needs in one call.
function M.snapshot(player, options)
    local record, index = M.select(player, options)
    if record == nil then return nil end
    local localdata = M.local_data(player)
    return {
        id = index,
        record = record,
        origin = record.origin,
        origin_old = record.origin_old,
        simulation_time = record.simulation_time,
        simulation_time_old = record.simulation_time_old,
        choked = record.choked,
        animated_simulation = localdata and localdata.last_animated_simulation or 0,
    }
end

-- ------------------------------------------------------------------ animation
-- The animation fix has to animate the model between the two snapshots the
-- record was built from, otherwise bones are built at the wrong place and the
-- hitboxes disagree with what the ragebot aims at.
function M.interpolate_origin(record, target_ticks)
    if record == nil then return nil end
    local origin = record.origin
    local origin_old = record.origin_old
    if origin == nil then return nil end
    if origin_old == nil or M.config.interpolation == false then
        return { x = origin.x, y = origin.y, z = origin.z }
    end

    local current = tonumber(record.simulation_time)
    local previous = tonumber(record.simulation_time_old)
    local target = tonumber(target_ticks) or M.server_ticks()

    local fraction = 1
    if current and previous and current > previous then
        fraction = clamp((target - previous) / (current - previous), 0, 1)
    end

    return {
        x = origin_old.x + (origin.x - origin_old.x) * fraction,
        y = origin_old.y + (origin.y - origin_old.y) * fraction,
        z = origin_old.z + (origin.z - origin_old.z) * fraction,
        fraction = fraction,
    }
end

function M.origin_for(player, options, target_ticks)
    local snapshot = M.snapshot(player, options)
    if snapshot == nil then return nil, nil end
    return M.interpolate_origin(snapshot.record, target_ticks), snapshot
end

-- What a backtrack resolver wants: the record id that should be shot, with the
-- crosshair preference weighted against staleness. With a knife or the taser in
-- hand (and `weapon_policy = 'max_backtrack'`) the deepest acceptable record
-- wins instead - see M.select_melee.
function M.select_for_backtrack(player, options)
    local opts = options or {}
    if opts.mode == nil and M.config.weapon_policy == 'max_backtrack' then
        local kind = M.weapon_kind()
        if kind ~= nil then
            local record, id = M.select_melee(player, { weapon = kind, skip_first = opts.skip_first })
            return id, record
        end
    end
    local record, id = M.select(player, { mode = opts.mode or 'hybrid', skip_first = opts.skip_first })
    return id, record
end

-- Same call, but the caller decides when the melee policy applies. Handy for a
-- script that tracks its own weapon state (knife out but a grenade is queued).
function M.select_for_weapon(player, kind, options)
    if kind == 'knife' or kind == 'taser' then
        return M.select_melee(player, { weapon = kind, skip_first = (options or {}).skip_first })
    end
    return M.select(player, options)
end

-- Record that was on screen at the given server time, i.e. the window between
-- record.simulation_time and the next newer record.
function M.get_record_at(player, time, options)
    local records = M.records(player)
    if records == nil or time == nil then
        return nil, nil
    end

    for index = 1, #records do
        local record = records[index]
        local simulation = tonumber(record and record.simulation_time)
        if simulation ~= nil and simulation <= time then
            return record, index
        end
    end

    if options and options.fallback then
        local record = records[1]
        return record, record and 1 or nil
    end

    return nil, nil
end

-- compaction pass, exposed so it can be forced (and unit tested) without a
-- network update
function M.verify_records(data, now)
    local tracker = reloaded_0_5.lagrecord or reloaded_0_5
    return tracker:verify_records(data, now or M.server_ticks())
end

M.set_update_callback = M.api.set_update_callback
M.unset_update_callback = M.api.unset_update_callback
M.get_record = M.api.get_record
M.get_all = M.api.get_all

return M
