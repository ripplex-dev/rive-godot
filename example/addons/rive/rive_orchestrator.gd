extends Node
## One registration per atlas. Pass all its views, or none for offscreen output.
signal failed(atlas: RiveAtlas)
var _entries := {}

func track(atlas: RiveAtlas, views: Array = []):
	var refs := []
	for view in views:
		assert(view is CanvasItem or view is Node3D)
		refs.append(weakref(view))
	_entries[atlas.get_instance_id()] = [weakref(atlas), refs]

func untrack(atlas: RiveAtlas):
	_entries.erase(atlas.get_instance_id())

func _process(delta: float):
	var batch := _entries.duplicate()
	for id in batch:
		if not is_same(_entries.get(id), batch[id]): continue
		var atlas: RiveAtlas = batch[id][0].get_ref()
		if not atlas:
			_entries.erase(id)
		elif not atlas.advance(minf(delta, 1.0), false):
			untrack(atlas)
			failed.emit(atlas)
	for id in batch:
		if not is_same(_entries.get(id), batch[id]): continue
		var atlas: RiveAtlas = batch[id][0].get_ref()
		if not atlas: continue
		var views: Array = batch[id][1]
		var visible := views.is_empty()
		for ref in views:
			var view = ref.get_ref()
			if view and view.is_inside_tree() and view.is_visible_in_tree():
				visible = true
				break
		if visible and not atlas.render_pending():
			untrack(atlas)
			failed.emit(atlas)
