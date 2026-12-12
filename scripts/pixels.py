"""Check the three sprite regions in the landscape jellyfish sample."""
import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageStat

atlas = Image.open(Path(sys.argv[1]) / 'tiles.png')
if atlas.mode != 'RGBA' or atlas.size != (1032, 1032):
    raise SystemExit('expected 1032x1032 RGBA atlas')
padding = atlas.getchannel('A')
for x, y in ((2, 2), (518, 2), (2, 518)):
    box = (x, y, x + 512, y + 512)
    if not padding.crop(box).getbbox():
        raise SystemExit(f'empty tile {box}')
    padding.paste(0, box)
if padding.getbbox():
    raise SystemExit('nontransparent gutter or unused tile')

for frame in (0, 15, 39, 63, 91):
    path = Path(sys.argv[1]) / f"atlas{frame}.png"
    image = Image.open(path).convert("RGB")
    regions = []
    for dx, dy in ((-374, -32), (0, 32), (374, -32)):
        x, y = image.width // 2 + dx, image.height // 2 + dy
        region = image.crop((x - 130, y - 153, x + 130, y + 125))
        if sum(region.getchannel("G").histogram()[121:]) < 1000:
            raise SystemExit(f"{path}: missing sprite at {x},{y}")
        regions.append(region)
    left, right = [sum(ImageStat.Stat(ImageChops.difference(regions[i], regions[1])).mean)
                   for i in (0, 2)]
    print(f"{path}: RGB distance to center {left:.2f}, {right:.2f}")
    # After the second switch, returning to Off does not reset animation time.
    if frame == 15 and max(left, right) > 2:
        raise SystemExit("initial poses differ")
    if frame == 39 and (left < 5 or right > 2):
        raise SystemExit("only the left sprite should have changed pose")
    if frame == 63 and right < 5:
        raise SystemExit("right sprite did not change pose")
