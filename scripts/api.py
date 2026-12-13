"""Check only the Godot class methods and RD constants used by atlas.cpp."""
import json
import os
from pathlib import Path
import re
import subprocess

methods = {
    'RenderingServer': 'get_rendering_device is_on_render_thread get_current_rendering_driver_name',
    'RenderingDevice': 'texture_create texture_create_from_extension free_rid get_driver_resource',
    'Texture2DRD': 'set_texture_rd_rid',
    'RDTextureFormat': 'set_format set_width set_height set_usage_bits add_shareable_format',
}
constants = set(re.findall(r'RD::([A-Z_0-9]{2,})', Path('src/atlas.cpp').read_text()))
work = Path('build/api')
work.mkdir(parents=True, exist_ok=True)
subprocess.run(['/Applications/Godot.app/Contents/MacOS/Godot', '--headless', '--dump-extension-api'],
               cwd=work, env=dict(os.environ, HOME=str(work.resolve())), check=True)

def subset(path, minor):
    api = json.loads(path.read_text())
    header = api['header']
    if (header['version_major'], header['version_minor'], header['precision']) != (4, minor, 'single'):
        raise SystemExit(f'wrong API: {header}')
    classes = {c['name']: c for c in api['classes']}
    result = {}
    for name, used in methods.items():
        hashes = {m['name']: m['hash'] for m in classes[name]['methods'] if m['name'] in used.split()}
        for method in used.split():
            result[f'{name}.{method}'] = hashes[method]
    enums = {v['name']: v['value'] for e in classes['RenderingDevice']['enums'] for v in e['values']}
    result.update({key: enums[key] for key in sorted(constants)})
    return result

bindings = subset(Path('build/android/gdextension/extension_api.json'), 5)
engine = subset(work / 'extension_api.json', 8)
for key, value in bindings.items():
    if value != engine[key]:
        raise SystemExit(f'{key}: {value} != {engine[key]}')
    print(key, value)
