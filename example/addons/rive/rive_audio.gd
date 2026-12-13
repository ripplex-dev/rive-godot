extends AudioStreamPlayer
## Add to the tree before attach. Use one consumer per atlas.
var _source: WeakRef

func attach(atlas: RiveAtlas) -> bool:
	var rate := int(AudioServer.get_mix_rate())
	if not is_inside_tree() or not atlas.enable_audio(rate): return false
	detach()
	var generator := AudioStreamGenerator.new()
	generator.mix_rate = rate
	generator.buffer_length = 0.08
	stream = generator
	_source = weakref(atlas)
	play()
	set_process(true)
	return true

func detach():
	stop()
	_source = null
	set_process(false)

func _process(_delta):
	if stream_paused: return
	var atlas: RiveAtlas = _source.get_ref() if _source else null
	if not atlas or not playing:
		detach()
		return
	var playback := get_stream_playback() as AudioStreamGeneratorPlayback
	var count := mini(playback.get_frames_available(), 8192)
	if count > 0:
		var frames := atlas.read_audio(count)
		if frames.is_empty() or not playback.push_buffer(frames): detach()

func _exit_tree():
	detach()
