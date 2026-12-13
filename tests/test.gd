extends SceneTree

func _initialize():
	_run.call_deferred()

func _run():
	var sample = load("res://rating.gd").new()
	root.add_child(sample)
	var control = sample.stars
	control.size = Vector2(100, 100)
	var atlas = sample.atlas
	var mouse := InputEventMouseButton.new()
	for key in [1, 2, -1, -2]:
		mouse.button_index = absi(key)
		mouse.pressed = key > 0
		control._gui_input(mouse)
	assert(atlas.events == [["down",0,0],["down",0,1],["up",0,0],["up",0,1]])
	atlas.events.clear()
	var touch := InputEventScreenTouch.new()
	touch.pressed = true
	control._gui_input(touch)
	touch.long_press = true
	control._gui_input(touch)
	touch.pressed = false
	control._gui_input(touch)
	assert(atlas.events == [["down",1,0],["up",1,0],["exit",1,0]])
	touch.long_press = false
	touch.pressed = true
	control._gui_input(touch)
	sample.notification(Node.NOTIFICATION_APPLICATION_PAUSED)
	assert(atlas.events.has(["cancel",1,0]) and not atlas.active and not sample.is_processing())
	sample.notification(Node.NOTIFICATION_APPLICATION_RESUMED)
	assert(atlas.active and atlas.opens == 2 and sample.is_processing())
	sample._process(0.01)
	assert(atlas.active and atlas.opens == 3)
	sample._process(0.01)
	assert(not atlas.active and atlas.opens == 3 and not sample.is_processing())
	sample.free()
	var scheduler := preload("res://addons/rive/rive_orchestrator.gd").new()
	var first := RiveAtlas.new()
	var second := RiveAtlas.new()
	var target := weakref(second) as WeakRef
	scheduler.track(first)
	scheduler.track(first)
	scheduler.track(second)
	first.rive_event.connect(func(_i, _event, _props, _delay):
		scheduler.untrack(first)
		scheduler.track(target.get_ref())
	, CONNECT_ONE_SHOT)
	scheduler._process(0.016)
	assert(first.events == ["tick"] and second.events.is_empty())
	scheduler._process(0.016)
	assert(second.events == ["tick", "draw"])
	second = null
	scheduler._process(0.016)
	assert(scheduler._entries.is_empty())
	scheduler.free()
	var player := preload("res://addons/rive/rive_audio.gd").new()
	root.add_child(player)
	assert(not player.attach(first))
	first.active = true
	assert(player.attach(first))
	player.stream_paused = true
	player._process(0)
	assert(player.stream_paused)
	player.stream_paused = false
	player._process(0)
	assert(not player.playing)
	player.free()
	# Let the audio mixer release the stopped playback before engine shutdown.
	await create_timer(0.15).timeout
	print("Host checks passed")
	quit()
