class_name RiveAtlas
extends RefCounted

signal rive_event(index, event, props, delay)
signal repacked(texture)
func hit_test(_index, point): return point.x > 50
var events := []
var opens := 0
var active := false

func open(_bytes, _count) -> Texture2DRD:
	assert(not active)
	opens += 1
	active = true
	return Texture2DRD.new()

func close(): active = false
func advance(_delta, render := true):
	if not render:
		events.append("tick")
		rive_event.emit(0, "tick", {}, 0.0)
	return not render
func render_pending():
	events.append("draw")
	return true
func enable_audio(_rate): return active
func read_audio(_count) -> PackedVector2Array: return PackedVector2Array()
func region(_index): return Rect2(0, 0, 100, 100)
func pointer(_index, phase, _point, id := 0, button := 0, _time := 0.0):
	assert(active)
	events.append([phase, id, button])
