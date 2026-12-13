extends SceneTree

func _init():
	var pack := PCKPacker.new()
	if pack.pck_start("build/Atlas.app/Atlas.pck") != OK:
		quit(1)
		return
	var paths := ["project.godot", "stage.tscn", "rating.riv", "addons/rive/rive_control.gd",
			"addons/rive/rive.gdextension", ".godot/extension_list.cfg", ".godot/global_script_class_cache.cfg"]
	paths.append_array(["addons/rive/rive_orchestrator.gd", "addons/rive/rive_audio.gd"])
	if OS.get_environment("RIVE_SAMPLE") == "rating":
		paths.append("rating.gd")
	elif OS.get_environment("RIVE_SAMPLE") == "benchmark":
		paths.append_array(["stage.gd", "jellyfish_test.riv", "car_widgets_v01.riv", "data_viz_demo.riv"])
	else:
		paths.append_array(["sound.riv", "component_list_1.riv", "global_viewmodels_test.riv", "runtime_nested_inputs.riv", "walle.riv", "eve-317.png", "walle-370.png"])
		paths.append_array(["school.gd", "stage.gd", "jellyfish_test.riv", "light_switch.riv", "drag_event.riv", "click_event.riv"])
	for path in paths:
		if pack.add_file("res://" + path, "build/assets/" + path) != OK:
			quit(1)
			return
	quit(0 if pack.flush() == OK else 1)
