extends Node2D

const RiveControl = preload("res://addons/rive/rive_control.gd")
var atlas := RiveAtlas.new()
var stars := RiveControl.new()
var caption := Label.new()

func _ready():
	add_child(caption)
	caption.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	caption.add_theme_font_size_override("font_size", 28)
	caption.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(stars)
	get_viewport().size_changed.connect(_layout)
	_layout()
	var texture := atlas.open(FileAccess.get_file_as_bytes("res://rating.riv"), 1)
	if not stars.attach(atlas, texture):
		caption.text = "Could not load rating.riv"
		set_process(false)
		return
	caption.text = "Tap a star to rate"
	atlas.rive_event.connect(_event)

func _layout():
	var size := get_viewport_rect().size
	stars.size = size
	caption.size.x = size.x
	caption.position.y = size.y * 0.73

func _event(index: int, event: String, properties: Dictionary, delay: float):
	print("RATING ", index, " ", event, " ", properties, " ", delay)
	if properties.has("rating"):
		caption.text = "%d / 5" % properties.rating

func _process(delta):
	if not atlas.advance(minf(delta, 0.1)):
		stars.detach()
		caption.text = "Rendering stopped"
		set_process(false)

func _exit_tree():
	stars.detach()
	atlas.close()
