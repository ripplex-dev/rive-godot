extends Node2D

const RiveControl = preload("res://addons/rive/rive_control.gd")
var atlas := RiveAtlas.new()
var stars := RiveControl.new()
var caption := Label.new()
var report: FileAccess
var retried := false

func record(line: String):
	if report:
		report.store_line(line)
		report.flush()

func _contact(event: InputEvent):
	if event is InputEventScreenTouch and event.device != InputEvent.DEVICE_ID_EMULATION:
		if RiveControl.is_long_press_notification(event): return
		var phase := "cancel" if event.canceled else ("down" if event.pressed else "up")
		record("%s %d" % [phase, event.index])

func _ready():
	if ProjectSettings.get_setting("application/rive/trace_contacts", false):
		report = FileAccess.open("user://rating.txt", FileAccess.WRITE)
		record("%d %s" % [OS.get_process_id(), FileAccess.get_sha256("res://rating.gd")])
		stars.gui_input.connect(_contact)
	add_child(caption)
	caption.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	caption.add_theme_font_size_override("font_size", 28)
	caption.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(stars)
	get_viewport().size_changed.connect(_layout)
	_layout()
	atlas.rive_event.connect(_event)
	_open()

func _open():
	var texture := atlas.open(FileAccess.get_file_as_bytes("res://rating.riv"), 1)
	if not stars.attach(atlas, texture):
		atlas.close()
		caption.text = "Could not load rating.riv"
		set_process(false)
		return
	caption.text = "Tap a star to rate"
	set_process(true)

func _notification(what):
	if not is_node_ready(): return
	if what == NOTIFICATION_APPLICATION_PAUSED:
		set_process(false)
		stars.detach()
		atlas.close()
	elif what == NOTIFICATION_APPLICATION_RESUMED and not is_processing():
		retried = false
		_open()

func _layout():
	var size := get_viewport_rect().size
	stars.size = size
	caption.size.x = size.x
	caption.position.y = size.y * 0.73

func _event(index: int, event: String, properties: Dictionary, delay: float):
	print("RATING ", index, " ", event, " ", properties, " ", delay)
	if event == "Star" and properties.has("rating"):
		record("star %d" % properties.rating)
		caption.text = "%d / 5" % properties.rating

func _process(delta):
	if not atlas.advance(minf(delta, 0.1)):
		stars.detach()
		atlas.close()
		if retried:
			caption.text = "Rendering stopped"
			set_process(false)
		else:
			retried = true
			_open()

func _exit_tree():
	stars.detach()
	atlas.close()
