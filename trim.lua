local from, to = 0, nil

local function clock(t)
	return string.format("%d:%05.2f", math.floor(t / 60), t % 60)
end

local function show()
	local last = to or mp.get_property_number("duration", 0)
	mp.osd_message(string.format("keep %s to %s\ni start   o end   enter save   q cancel", clock(from), clock(last)), 3600)
end

mp.register_event("file-loaded", show)
mp.register_event("playback-restart", show)

mp.add_forced_key_binding("i", "trim-start", function()
	from = mp.get_property_number("time-pos", 0)
	if to and to <= from then to = nil end
	show()
end)

mp.add_forced_key_binding("o", "trim-end", function()
	local now = mp.get_property_number("time-pos", 0)
	if now > from then to = now end
	show()
end)

local function save()
	local last = to or mp.get_property_number("duration", 0)
	local f = last > from and io.open(os.getenv("MARKS"), "w")
	if f then
		f:write(string.format("%.3f %.3f\n", from, last))
		f:close()
	end
	mp.command("quit")
end

mp.add_forced_key_binding("ENTER", "trim-save", save)
mp.add_forced_key_binding("KP_ENTER", "trim-save-keypad", save)
