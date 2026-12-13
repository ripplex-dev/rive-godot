extends Node2D

const School = preload("res://school.gd")
const RUNS := 50
var school: School
var ready_to_play := false
var report := FileAccess.open("user://atlas.txt", FileAccess.WRITE)

func record(line: String):
	print("ATLAS ", line)
	report.store_line(line)
	report.flush()

func test_cleanup(bytes: PackedByteArray) -> bool:
	var probe := RiveAtlas.new()
	if probe.open(bytes, 0) or probe.open(bytes, 17) or probe.open(PackedByteArray([1, 2, 3, 4]), 1):
		return false
	if RiveAtlas.live_counts() != Vector2i.ZERO:
		return false
	var texture := probe.open(bytes, 1)
	if not texture or probe.open(bytes, 1) or not probe.advance(1.0 / 60):
		return false
	var rid := texture.texture_rd_rid
	if RiveAtlas.live_counts() != Vector2i.ONE or not RenderingServer.get_rendering_device().texture_is_valid(rid):
		return false
	probe = null
	return RiveAtlas.live_counts() == Vector2i.ZERO and not RenderingServer.get_rendering_device().texture_is_valid(rid)

func test_shared(bytes: PackedByteArray) -> bool:
	var before := RiveFile.import_count()
	if RiveFile.acquire(PackedByteArray([1,2,3,4]), "school:v1"): return false
	var file := RiveFile.acquire(bytes, "school:v1")
	var a := RiveAtlas.new()
	var b := RiveAtlas.new()
	if not file or a.open_file(file, 1, "missing"): return false
	if not a.open_file(file, 1) or not a.advance(0): return false
	file = null
	if not b.open_file(RiveFile.acquire(bytes, "school:v1"), 2, "", "", false, 192): return false
	if RiveAtlas.live_counts() != Vector2i(2,1) or RiveFile.import_count() != before+1: return false
	if not a.set_bool(0, "BodyisHover", true) or b.input_value(0, "BodyisHover") != false: return false
	for i in 8:
		if not b.advance(0.016) or not a.advance(0.016): return false
	a.close()
	if not b.advance(0.016) or not b.set_bool(1, "BodyisHover", true): return false
	b.close()
	if RiveAtlas.live_counts() != Vector2i.ZERO: return false
	file = RiveFile.acquire(bytes, "school:v1")
	var other := RiveFile.acquire(bytes, "school:v2")
	var sizes := PackedVector2Array([Vector2(180,100)])
	if not file.configure_pool(1,true): return false
	var first := a.open_tiles(file, sizes)
	if not first or first.get_size() != sizes[0] or b.open_tiles(file, sizes) or not a.advance(0): return false
	var rid := first.texture_rd_rid
	a.close()
	if first.get_width() != 0 or file.pool_counts() != Vector2i(0,1): return false
	var reused := b.open_tiles(file, sizes)
	if not reused or reused.texture_rd_rid != rid or not b.advance(0): return false
	if not b.set_bool(0, "BodyisHover", true) or b.repack(PackedVector2Array([Vector2.ZERO])): return false
	var tile := preload("res://addons/rive/rive_control.gd").new()
	if not tile.attach(b, reused): return false
	sizes.append(Vector2(100,180))
	var grown := b.repack(sizes)
	if not grown or reused.get_width() != 0 or tile._texture != grown or tile._source != Rect2(106,2,180,100): return false
	if not b.input_value(0, "BodyisHover") or b.region(0).intersects(b.region(1)): return false
	for fit in 8:
		if not b.set_layout(1,fit,Vector2(1,-1),2) or not b.advance(0.016): return false
	if b.set_layout(1,8) or not b.repack(sizes.slice(0,1)) or b.region(1).has_area(): return false
	tile.free()
	b.close()
	if not file.configure_pool(0) or file.pool_counts() != Vector2i.ZERO: return false
	return file != other and RiveFile.import_count() == before+3

func test_media() -> bool:
	var bytes := FileAccess.get_file_as_bytes("res://walle.riv")
	if RiveFile.acquire(bytes): return false
	var assets := {317: FileAccess.get_file_as_bytes("res://eve-317.png"), 370: FileAccess.get_file_as_bytes("res://walle-370.png")}
	if not RiveFile.acquire(bytes, "", assets): return false
	print("Media external")
	var a := RiveAtlas.new()
	if not a.open(FileAccess.get_file_as_bytes("res://runtime_nested_inputs.riv"), 1, "MainArtboard"): return false
	if not a.set_bool(0, "CircleOuterState", true, "CircleOuter") or a.input_value(0, "CircleOuterState", "CircleOuter") != true: return false
	a.close()
	print("Media nested")
	var file := RiveFile.acquire(FileAccess.get_file_as_bytes("res://global_viewmodels_test.riv"))
	var colors := RiveModel.create(file, "GlobalColors")
	if not a.open_file(file, 1) or not colors or not colors.write("c1", Color.RED): return false
	if not a.bind_model(0, colors, "GlobalColors") or a.model(0, "GlobalColors").read("c1") != Color.RED or not a.advance(0): return false
	a.close()
	print("Media globals")
	file = RiveFile.acquire(FileAccess.get_file_as_bytes("res://component_list_1.riv"))
	if not a.open_file(file, 1, "Main") or RiveModel.create(file, "MainVM", "missing"): return false
	var model := RiveModel.create(file, "MainVM")
	if not model or not a.bind_model(0, model) or model.read("Buttons") != 8: return false
	var changes := []
	a.property_changed.connect(func(i, path, value): changes.append([i,path,value]))
	if not a.watch_property(0, "Buttons") or not model.insert("Buttons", 0, "ItemVM"): return false
	if not model.item("Buttons", 0).write("Label", "new") or not a.advance(0): return false
	print("Media list ", changes)
	if changes != [[0,"Buttons",9]] or not a.watch_property(0, "Buttons", false): return false
	if not model.swap_items("Buttons",0,1) or model.item("Buttons",1).read("Label") != "new": return false
	if not model.remove("Buttons",1) or not a.advance(0) or changes.size() != 1: return false
	a.close()
	if not a.open(FileAccess.get_file_as_bytes("res://sound.riv"), 1): return false
	var player := preload("res://addons/rive/rive_audio.gd").new()
	add_child(player)
	player.volume_db = -80
	if not player.attach(a) or not a.play_audio(0,"Event"): return false
	var audible := false
	for sample in a.read_audio(8192):
		if sample.length_squared() > 0.000001: audible = true
	player._process(0)
	if not player.playing: return false
	a.close()
	player.free()
	return audible

func test_cancel() -> bool:
	# rating.riv commits on down. This fixture requires a completed click.
	var ui := RiveAtlas.new()
	var clicks := []
	ui.rive_event.connect(func(i, _event, _properties, _delay): clicks.append(i))
	var texture := ui.open(FileAccess.get_file_as_bytes("res://click_event.riv"), 2, "art-1", "sm-1")
	if not texture or not ui.advance(0): return false
	var point := Vector2(77, 77)
	ui.pointer(1, "down", point, 3)
	ui.pointer(1, "cancel", point, 3)
	ui.pointer(1, "up", point, 3)
	if not ui.advance(0.016) or not ui.advance(0.016) or not clicks.is_empty(): return false
	var control = preload("res://addons/rive/rive_control.gd").new()
	control.size = Vector2(512, 512)
	add_child(control)
	if not control.attach(ui, texture, 1): return false
	var touch := InputEventScreenTouch.new()
	touch.position = point
	touch.index = 2
	for reason in ["hidden", "removed", "focus", "paused", "system", "reset"]:
		touch.pressed = true
		control._gui_input(touch)
		match reason:
			"hidden":
				control.hide()
				control.show()
			"removed":
				remove_child(control)
				add_child(control)
			"focus": control.notification(NOTIFICATION_APPLICATION_FOCUS_OUT)
			"paused": control.notification(NOTIFICATION_APPLICATION_PAUSED)
			"system":
				touch.canceled = true
				control._gui_input(touch)
				touch.canceled = false
			"reset":
				if not control.reset_actor(): return false
		# A late long-press notification must not restart a canceled touch.
		if reason == "hidden":
			touch.long_press = true
			control._gui_input(touch)
		touch.pressed = false
		control._gui_input(touch)
		touch.long_press = false
		if not ui.advance(0.016) or not ui.advance(0.016) or not clicks.is_empty():
			print("UI unexpected click ", reason, clicks)
			return false
		for pressed in [true, false]:
			touch.pressed = pressed
			touch.long_press = not pressed and reason == "hidden"
			control._gui_input(touch)
		touch.long_press = false
		if not ui.advance(0.016) or not ui.advance(0.016) or clicks != [1]:
			print("UI failed click ", reason, clicks)
			return false
		clicks.clear()
	# Route two overlapping contacts through Godot, not directly to _gui_input.
	var right = preload("res://addons/rive/rive_control.gd").new()
	right.position = Vector2(550, 0)
	right.size = Vector2(384, 256)
	add_child(right)
	if not right.attach(ui, texture, 0): return false
	for cancel_left in [true, false]:
		for pressed in [true, false]:
			for id in [2, 7]:
				var contact := InputEventScreenTouch.new()
				contact.index = id
				contact.position = point if id == 2 else Vector2(614, 0) + point / 2
				contact.pressed = pressed
				contact.canceled = id == 2 and not pressed and cancel_left
				get_viewport().push_input(contact, true)
		if not ui.advance(0.016) or not ui.advance(0.016): return false
		if clicks != ([0] if cancel_left else [0, 1]):
			print("UI unexpected concurrent clicks ", cancel_left, clicks)
			return false
		clicks.clear()
	right.free()
	control.free()
	ui.close()
	print("UI canceled hidden removed focus paused system reset; concurrent touches isolated")
	return true

func test_ui() -> bool:
	if not test_cancel(): return false
	var ui := RiveAtlas.new()
	var ratings := []
	ui.rive_event.connect(func(i, event, properties, _delay): ratings.append([i, event, properties.get("rating")]))
	var bytes := FileAccess.get_file_as_bytes("res://rating.riv")
	if ui.open(bytes, 1, "missing") or ui.open(bytes, 1, "", "", false, 63): return false
	var texture := ui.open(bytes, 2, "New Artboard", "State Machine 1", true, 256)
	if not texture or not ui.advance(0): return false
	var point := Vector2(164, 126)
	if ui.input_value(0, "rating") != 0 or ui.fire(1, "missing"): return false
	if not ui.set_number(0, "rating", 2) or ui.input_value(0, "rating") != 2: return false
	if not ui.hit_test(1, point) or ui.hit_test(1, Vector2(-1, 126)): return false
	ui.pointer(1, "down", point, 3)
	ui.pointer(1, "up", point, 3)
	if not ui.advance(0.016) or not ui.advance(0.016): return false
	if ratings != [[0, "Star", 2.0], [1, "Star", 4.0]]: return false
	if ui.input_value(0, "rating") != 2: return false
	ui.close()
	print("UI rating ", ratings)
	if not ui.open(FileAccess.get_file_as_bytes("res://light_switch.riv"), 2) or not ui.advance(0): return false
	if not ui.set_bool(0, "On", false) or not ui.set_bool(1, "On", false): return false
	if not ui.reset_actor(1) or ui.reset_actor(2) or not ui.advance(0): return false
	if ui.input_value(0, "On") != false or ui.input_value(1, "On") != true: return false
	var scheduler := preload("res://addons/rive/rive_orchestrator.gd").new()
	var view := Node2D.new()
	add_child(view)
	view.hide()
	scheduler.track(ui, [view, view])
	var count := ui.draw_count()
	for i in 90: scheduler._process(0.016)
	if ui.draw_count() != count: return false
	view.show()
	scheduler._process(0.016)
	if ui.draw_count() != count+1: return false
	for i in 10: scheduler._process(0.016)
	if ui.draw_count() != count+1: return false
	ui.set_always_draw(true)
	scheduler._process(0.016)
	if ui.draw_count() != count+2: return false
	scheduler.untrack(ui)
	scheduler.free()
	view.free()
	ui.close()
	print("UI reset isolated")
	if not ui.open(FileAccess.get_file_as_bytes("res://drag_event.riv"), 2) or not ui.advance(0.1): return false
	var initial = ui.read_property(0, "isClicked")
	print("UI initial VM ", initial)
	if typeof(initial) != TYPE_BOOL or ui.write_property(0, "missing", true): return false
	if not ui.write_property(0, "isClicked", not initial) or ui.read_property(0, "isClicked") == initial or ui.read_property(1, "isClicked") != initial: return false
	var phases := ["down", "move", "move", "cancel"]
	for step in phases.size():
		ui.pointer(1, phases[step], Vector2(256, 256) if step < 2 else Vector2(205, 205), 7)
		if not ui.advance(0.1): return false
	ui.close()
	print("UI binding isolated, cancel dispatched")
	return RiveAtlas.live_counts() == Vector2i.ZERO

# Repeated nonempty uploads fill Godot's transfer staging buffers on a worker.
# Only the render thread touches the atlas, reads the buffers or frees RIDs.
func upload_buffers(rd: RenderingDevice) -> Array[RID]:
	var buffers: Array[RID] = []
	var bytes := PackedByteArray()
	bytes.resize(256 * 1024)
	for i in 32:
		bytes[0] = i + 1
		buffers.append(rd.storage_buffer_create(bytes.size(), bytes))
	return buffers

func _ready():
	var stage_hash := FileAccess.get_sha256("res://stage.gd")
	record("%s %s %s %s %s %d" % [OS.get_name(), Engine.get_version_info().string, RenderingServer.get_current_rendering_driver_name(), RiveAtlas.source_hash(), stage_hash, OS.get_process_id()])
	if not test_ui():
		record("FAIL UI")
		return
	var bytes := FileAccess.get_file_as_bytes("res://jellyfish_test.riv")
	if not test_shared(bytes) or RiveAtlas.live_counts() != Vector2i.ZERO:
		record("FAIL shared")
		return
	record("PASS shared")
	if not test_media() or RiveAtlas.live_counts() != Vector2i.ZERO:
		record("FAIL media")
		return
	record("PASS media")
	for run in range(1, RUNS + 1):
		var sample := run == 5 or run == RUNS
		if not test_cleanup(bytes):
			record("FAIL partial init or destructor")
			return
		school = School.new()
		add_child(school)
		if not school.texture or school.atlas.set_bool(3, "BodyisHover", true) or school.atlas.set_bool(0, "missing", true):
			record("FAIL open or input validation")
			return
		var rid := school.texture.texture_rd_rid
		var rd := RenderingServer.get_rendering_device()
		if RiveAtlas.live_counts() != Vector2i.ONE or not rd.texture_is_valid(rid) or school.texture.get_size() != Vector2(1032, 1032):
			record("FAIL atlas")
			return
		if OS.get_name() == "Android":
			var worker := Thread.new()
			if worker.start(upload_buffers.bind(rd)) != OK:
				record("FAIL worker start")
				return
			var advanced := school.atlas.advance(0)
			var buffers: Array[RID] = worker.wait_to_finish()
			var valid := buffers.size() == 32
			for i in buffers.size():
				if not buffers[i].is_valid():
					valid = false
					continue
				var first := rd.buffer_get_data(buffers[i], 0, 4)
				valid = valid and first.size() == 4 and first[0] == i + 1
				rd.free_rid(buffers[i])
			if not advanced or not valid:
				record("FAIL concurrent upload")
				return
		for frame in 96:
			if frame in [20, 44, 68]:
				for i in 3:
					if not school.change(i, (frame == 20 and i == 0) or (frame == 44 and i == 2)):
						record("FAIL input")
						return
			if not school.atlas.advance(1.0 / 60):
				record("FAIL advance")
				return
			await RenderingServer.frame_post_draw
			if frame == 0 and sample:
				if get_viewport().get_texture().get_image().save_png("user://atlas0.png") != OK:
					record("FAIL first frame")
					return
			if frame in [15, 39, 63, 91]:
				var states := ""
				for i in 3:
					var names := school.atlas.animations(i)
					var on := names.has("BodyisOn")
					if on == names.has("BodyisOff"):
						record("FAIL ambiguous animations %s" % str(names))
						return
					states += "1" if on else "0"
				record("%d:%d %s" % [run, frame, states])
				if states != {15:"000", 39:"100", 63:"001", 91:"000"}[frame]:
					record("FAIL state isolation")
					return
				if sample and get_viewport().get_texture().get_image().save_png("user://atlas%d.png" % frame) != OK:
					record("FAIL capture")
					return
		# Read the RD image only after its last draw. Readback changes the Vulkan layout.
		if sample:
			var raw := rd.texture_get_data(rid, 0)
			if raw.size() != 1032 * 1032 * 4 or Image.create_from_data(1032, 1032, false, Image.FORMAT_RGBA8, raw).save_png("user://tiles.png") != OK:
				record("FAIL atlas capture")
				return
		remove_child(school)
		school.atlas.close()
		# Godot 4.8 keeps the old numeric RID in the wrapper after detaching.
		var released := school.texture.get_size() == Vector2.ZERO and not rd.texture_is_valid(rid) and not school.atlas.advance(0)
		school.free()
		var live := RiveAtlas.live_counts()
		if not released or live != Vector2i.ZERO:
			record("FAIL release")
			return
		record("%d closed sessions=%d contexts=%d" % [run, live.x, live.y])
		await get_tree().process_frame
		if sample:
			await get_tree().create_timer(0.5).timeout
			record("mem %d %d" % [run, RiveAtlas.footprint_kib()])
			await get_tree().create_timer(2.0).timeout
	school = School.new()
	add_child(school)
	if school.texture and school.atlas.advance(0):
		ready_to_play = true
		record("PASS interactive")
	else:
		record("FAIL reopen")

func _process(delta):
	if ready_to_play and not school.atlas.advance(minf(delta, 1.0)):
		ready_to_play = false
		record("FAIL interactive")

func _input(event):
	if ready_to_play and event is InputEventScreenTouch and event.pressed:
		var i := clampi(roundi((event.position.x - get_viewport_rect().size.x * 0.5) / 374) + 1, 0, 2)
		school.change(i, not school.active[i])
		record("tap %d %s" % [i, school.active[i]])
