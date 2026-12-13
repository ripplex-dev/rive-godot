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
	print("Host checks passed")
	quit()
