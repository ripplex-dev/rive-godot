extends Node2D

const LEVELS = [512,192,192,512,192]
const FILES = ["jellyfish_test", "car_widgets_v01", "data_viz_demo"]
var report: FileAccess
var objects := Node3D.new()
var tick := 0

func log_line(s: String):
	report.store_line(s)
	report.flush()
	print("BENCH ",s)

func _notification(what):
	if what == NOTIFICATION_APPLICATION_PAUSED and report:
		log_line("INTERRUPTED")

func _ready():
	DirAccess.make_dir_recursive_absolute("user://ab")
	report = FileAccess.open("user://ab/run.txt",FileAccess.WRITE)
	log_line("%d %s %s %s" % [OS.get_process_id(),RenderingServer.get_current_rendering_driver_name(),RiveAtlas.source_hash(),FileAccess.get_sha256("res://stage.gd")])
	var camera := Camera3D.new()
	camera.position.z = 10
	add_child(camera)
	add_child(objects)
	for k in 2:
		var light := DirectionalLight3D.new()
		light.rotation_degrees = Vector3(-35,40 if k else -65,0)
		light.light_color = Color(0.2,0.45,0.8) if k else Color(0.18,0.75,0.55)
		light.shadow_enabled = k == 0
		add_child(light)
	var mesh := TorusMesh.new()
	mesh.rings = 32
	mesh.ring_segments = 16
	for i in 144:
		var node := MeshInstance3D.new()
		node.mesh = mesh
		node.position = Vector3((i%18-8.5)*1.85,(floori(i/18.0)-3.5)*1.9,-1.0-sin(i))
		node.rotation = Vector3(i,i*0.27,0)
		objects.add_child(node)
	var mat := CanvasItemMaterial.new()
	mat.blend_mode = CanvasItemMaterial.BLEND_MODE_PREMULT_ALPHA
	for level in LEVELS.size():
		var n := 16
		var side: int = LEVELS[level]
		var atlases = []
		var layer := Node2D.new()
		add_child(layer)
		var start := Time.get_ticks_usec()
		if n:
			for j in FILES.size():
				var count: int = n if not j else 1
				var a := RiveAtlas.new()
				var data := FileAccess.get_file_as_bytes("res://%s.riv"%FILES[j])
				var before := RiveAtlas.footprint_kib()
				var t0 := Time.get_ticks_usec()
				var tex := a.open(data,count,"","",false,side if not j else 512)
				var elapsed := Time.get_ticks_usec()-t0
				log_line("open %d %d %d %d %d"%[level,j,elapsed,before,RiveAtlas.footprint_kib()])
				if not tex:
					log_line("FAIL open "+FILES[j])
					return
				atlases.append(a)
				for i in count:
					var sprite := Sprite2D.new()
					sprite.texture = tex
					sprite.material = mat
					sprite.region_enabled = true
					sprite.region_rect = a.region(i)
					sprite.region_filter_clip_enabled = true
					var cols := mini(n,8)
					sprite.position = Vector2((i%cols+0.5)*1200/cols,330+floori(float(i)/cols)*145) if not j else Vector2(300 if j==1 else 900,142)
					sprite.scale = Vector2.ONE*(0.35*512/side if not j else 0.99)
					layer.add_child(sprite)
		var setup := Time.get_ticks_usec()-start
		var times := PackedInt64Array()
		var step := PackedInt64Array()
		var masks := PackedInt64Array()
		for frame in 361:
			times.append(Time.get_ticks_usec())
			if frame == 360: break
			for node in objects.get_children(): node.rotate_y(0.013)
			objects.rotation.z = sin(tick*0.006)*0.08
			tick += 1
			if frame == 22: log_line("mem %d %d"%[level,n])
			var t := Time.get_ticks_usec()
			if n and frame%30==5:
				for i in n:
					if level == 4 and (i+floori(frame/30.0))%2==0 and not atlases[0].reset_actor(i):
						log_line("FAIL reset on")
						return
					if not atlases[0].set_bool(i,"BodyisHover",(i+floori(frame/30.0))%2==0):
						log_line("FAIL input")
						return
			for a in atlases:
				if not a.advance(1.0/60):
					log_line("FAIL step")
					return
			step.append(Time.get_ticks_usec()-t)
			var mask := 0
			for i in n:
				var names = atlases[0].animations(i)
				if names.has("BodyisOn") == names.has("BodyisOff"):
					log_line("FAIL ambiguous %d %d %s"%[frame,i,str(names)])
					return
				if names.has("BodyisOn"): mask |= 1<<i
			masks.append(mask)
			await RenderingServer.frame_post_draw
		var base := "user://ab/%d"%level
		var f := FileAccess.open(base+".csv",FileAccess.WRITE)
		f.store_line("frame,interval_us,step_us,mask")
		for i in 360: f.store_line("%d,%d,%d,%d"%[i,times[i+1]-times[i],step[i],masks[i]])
		f.close()
		log_line("end %d %d %d %d %d %d"%[level,n,setup,RiveAtlas.footprint_kib(),RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME),RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME)])
		if n:
			for a in atlases: log_line(str(a.animations(0)))
		if get_viewport().get_texture().get_image().save_png(base+".png") != OK:
			log_line("FAIL png")
			return
		if n == 16:
			var begin := Time.get_ticks_usec()
			for i in n:
				if not atlases[0].reset_actor(i):
					log_line("FAIL reset")
					return
			var reset := Time.get_ticks_usec()
			if not atlases[0].advance(0.016):
				log_line("FAIL redraw")
				return
			await RenderingServer.frame_post_draw
			log_line("reset %d %d %d" % [level,reset-begin,Time.get_ticks_usec()-reset])
		layer.free()
		for a in atlases: a.close()
		if RiveAtlas.live_counts()!=Vector2i.ZERO:
			log_line("FAIL release")
			return
		await get_tree().process_frame
	if not await handoff(mat):
		log_line("FAIL handoff")
		return
	log_line("PASS")
	report.close()
	report = null

# Same bytes and scene, alternating owner lifetimes. Include the preload cost.
func handoff(mat: CanvasItemMaterial) -> bool:
	var bytes := FileAccess.get_file_as_bytes("res://data_viz_demo.riv")
	var sprite := Sprite2D.new()
	sprite.material = mat
	sprite.position = Vector2(600,320)
	add_child(sprite)
	var a := RiveAtlas.new()
	for mode in [0,1,2,2,1,0]:
		var start := Time.get_ticks_usec()
		var file := RiveFile.acquire(bytes,"panel") if mode else null
		if mode and (not file or not file.configure_pool(1 if mode == 2 else 0)): return false
		log_line("preload %d %d" % [mode,Time.get_ticks_usec()-start])
		for visit in 4:
			var before := RiveFile.import_count()
			start = Time.get_ticks_usec()
			sprite.texture = a.open_file(RiveFile.acquire(bytes,"panel"),1)
			var opened := Time.get_ticks_usec()
			if not sprite.texture or not a.advance(0): return false
			await RenderingServer.frame_post_draw
			var drawn := Time.get_ticks_usec()
			sprite.texture = null
			a.close()
			if RiveFile.import_count()-before != int(mode == 0): return false
			log_line("visit %d %d %d %d %d" % [mode,visit,opened-start,drawn-start,Time.get_ticks_usec()-drawn])
			await get_tree().process_frame
		file = null
		if RiveAtlas.live_counts() != Vector2i.ZERO: return false
	sprite.free()
	return true
