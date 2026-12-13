extends Control
## Shows one atlas region. The owner advances and closes the shared atlas.

const KEYS := {KEY_ESCAPE:256, KEY_ENTER:257, KEY_TAB:258, KEY_BACKSPACE:259,
	KEY_INSERT:260, KEY_DELETE:261, KEY_RIGHT:262, KEY_LEFT:263, KEY_DOWN:264,
	KEY_UP:265, KEY_PAGEUP:266, KEY_PAGEDOWN:267, KEY_HOME:268, KEY_END:269,
	KEY_CAPSLOCK:280, KEY_SCROLLLOCK:281, KEY_NUMLOCK:282, KEY_PRINT:283, KEY_PAUSE:284,
	KEY_KP_PERIOD:330, KEY_KP_DIVIDE:331, KEY_KP_MULTIPLY:332, KEY_KP_SUBTRACT:333,
	KEY_KP_ADD:334, KEY_KP_ENTER:335, KEY_MENU:348}
const WHEEL := [Vector2.DOWN, Vector2.UP, Vector2.RIGHT, Vector2.LEFT]
enum Hit { OPAQUE, CONTENT, IGNORE }
var hit_mode := Hit.OPAQUE

var _atlas: RiveAtlas
var _texture: Texture2DRD
var _index: int
var _source: Rect2
var _pressed := {}
var _mouse := Vector2.ZERO
var _mouse_buttons := 0

func _init():
	focus_mode = FOCUS_ALL
	var blend := CanvasItemMaterial.new()
	blend.blend_mode = CanvasItemMaterial.BLEND_MODE_PREMULT_ALPHA
	material = blend
	mouse_exited.connect(_mouse_exit)
	visibility_changed.connect(_cancel_if_hidden)

func attach(atlas: RiveAtlas, texture: Texture2DRD, index := 0) -> bool:
	detach()
	if not atlas or not texture: return false
	_source = atlas.region(index)
	if not _source.has_area():
		return false
	_atlas = atlas
	_atlas.repacked.connect(_repacked)
	_texture = texture
	_index = index
	queue_redraw()
	return true

func _repacked(texture: Texture2DRD):
	_cancel()
	_source = _atlas.region(_index)
	if not _source.has_area():
		detach()
		return
	_texture = texture
	queue_redraw()

func detach():
	_cancel()
	if _atlas: _atlas.repacked.disconnect(_repacked)
	_atlas = null
	_texture = null
	queue_redraw()

func reset_actor() -> bool:
	_cancel()
	return _atlas != null and _atlas.reset_actor(_index)

func _exit_tree():
	_cancel()

func _cancel_if_hidden():
	if not is_visible_in_tree(): _cancel()

func _notification(what):
	if what == NOTIFICATION_APPLICATION_FOCUS_OUT or what == NOTIFICATION_APPLICATION_PAUSED:
		_cancel()

func _cancel():
	if not _atlas: return
	for id in _pressed:
		_atlas.pointer(_index, "cancel", _pressed[id], id)
	_pressed.clear()
	_mouse_buttons = 0
	_mouse_exit()

func _mouse_exit():
	if _atlas and not _pressed.has(0):
		_atlas.pointer(_index, "exit", _mouse)

func _rect() -> Rect2:
	if not _source.has_area(): return Rect2()
	var extent := _source.size * minf(size.x / _source.size.x, size.y / _source.size.y)
	return Rect2((size - extent) * 0.5, extent)

func _has_point(point: Vector2) -> bool:
	var rect := _rect()
	if hit_mode == Hit.IGNORE or not _texture or _texture.get_width() <= 0 or not rect.has_point(point): return false
	return hit_mode == Hit.OPAQUE or _atlas.hit_test(_index, (point - rect.position) * _source.size / rect.size)

func _draw():
	if _texture and _texture.get_width() > 0:
		draw_texture_rect_region(_texture, _rect(), _source)

static func is_long_press_notification(event: InputEvent) -> bool:
	# Android repeats the down for a long press and marks the eventual release too.
	return event is InputEventScreenTouch and event.long_press and event.pressed and not event.canceled

func _gui_input(event: InputEvent):
	if not _atlas or event.device == InputEvent.DEVICE_ID_EMULATION: return
	if is_long_press_notification(event): return
	if event is InputEventKey:
		var key: int = KEYS.get(event.keycode, event.keycode)
		if key >= KEY_F1 and key <= KEY_F25: key = 290 + key - KEY_F1
		if key >= KEY_KP_0 and key <= KEY_KP_9: key = 320 + key - KEY_KP_0
		var mods := int(event.shift_pressed) + 2*int(event.ctrl_pressed) + 4*int(event.alt_pressed) + 8*int(event.meta_pressed)
		if _atlas.key_input(_index, key, mods, event.pressed, event.echo):
			accept_event()
		elif event.pressed and event.unicode >= 32 and not (event.ctrl_pressed or event.meta_pressed):
			if _atlas.text_input(_index, String.chr(event.unicode)): accept_event()
		return
	var rect := _rect()
	if not rect.has_area(): return
	if not (event is InputEventScreenTouch or event is InputEventScreenDrag or event is InputEventMouse or event is InputEventPanGesture): return
	var point: Vector2 = (event.position - rect.position) * _source.size / rect.size
	var time := Time.get_ticks_usec() / 1000000.0
	var id := 0
	var button := 0
	if event is InputEventScreenTouch or event is InputEventScreenDrag:
		id = event.index + 1
	elif event is InputEventPanGesture:
		_atlas.scroll(_index, point, -event.delta * _source.size / rect.size, time)
		return
	else:
		_mouse = point
		if event is InputEventMouseButton:
			if event.button_index >= MOUSE_BUTTON_WHEEL_UP:
				if event.pressed and event.button_index <= MOUSE_BUTTON_WHEEL_RIGHT:
					_atlas.scroll(_index, point, WHEEL[event.button_index - MOUSE_BUTTON_WHEEL_UP] * 48.0 * event.factor * _source.size / rect.size, time)
				return
			button = event.button_index - 1
	if event is InputEventScreenDrag or event is InputEventMouseMotion:
		if _pressed.has(id): _pressed[id] = point
		if id == 0 or _pressed.has(id): _atlas.pointer(_index, "move", point, id, button, time)
	elif event.canceled or not event.pressed:
		if id == 0:
			if event.canceled:
				_mouse_buttons = 0
			elif not (_mouse_buttons & (1 << button)):
				return
			else:
				_mouse_buttons &= ~(1 << button)
				if _mouse_buttons:
					_atlas.pointer(_index, "up", point, id, button)
					return
		if _pressed.erase(id):
			_atlas.pointer(_index, "cancel" if event.canceled else "up", point, id, button)
			if id != 0 or not rect.has_point(event.position): _atlas.pointer(_index, "exit", point, id)
	elif rect.has_point(event.position):
		grab_focus()
		if id == 0: _mouse_buttons |= 1 << button
		_pressed[id] = point
		_atlas.pointer(_index, "down", point, id, button)
