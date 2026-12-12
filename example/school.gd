extends Node2D

var atlas := RiveAtlas.new()
var texture: Texture2DRD
var active := [false, false, false]

func _ready():
	var bytes := FileAccess.get_file_as_bytes("res://jellyfish_test.riv")
	texture = atlas.open(bytes, active.size())
	if not texture:
		return
	var blend := CanvasItemMaterial.new()
	blend.blend_mode = CanvasItemMaterial.BLEND_MODE_PREMULT_ALPHA
	var center := get_viewport_rect().size * 0.5
	for i in active.size():
		var sprite := Sprite2D.new()
		sprite.texture = texture
		sprite.region_enabled = true
		sprite.region_rect = atlas.region(i)
		sprite.material = blend
		sprite.position = center + Vector2((i - 1) * 374, 32 if i == 1 else -32)
		sprite.scale = Vector2.ONE * 0.91
		add_child(sprite)

func change(index: int, on: bool) -> bool:
	if not atlas.set_bool(index, "BodyisHover", on):
		return false
	active[index] = on
	return true

func _exit_tree():
	for sprite in get_children():
		sprite.texture = null
	atlas.close()
