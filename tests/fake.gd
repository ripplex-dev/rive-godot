class_name RiveAtlas
extends RefCounted

signal rive_event(index, event, props, delay)
var events := []
var opens := 0
var active := false

func open(_bytes, _count) -> Texture2DRD:
	assert(not active)
	opens += 1
	active = true
	return Texture2DRD.new()

func close(): active = false
func advance(_delta): return false
func region(_index): return Rect2(0, 0, 100, 100)
func pointer(_index, phase, _point, id := 0, button := 0, _time := 0.0):
	assert(active)
	events.append([phase, id, button])
