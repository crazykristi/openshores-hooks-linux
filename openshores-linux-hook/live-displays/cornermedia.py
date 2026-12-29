#!/usr/bin/env python3
"""Pictures with a colour in each corner, as the launcher makes them, for hooktest: cornermedia.py FOLDER"""
import hashlib, io, os, struct, sys
from PIL import Image
os.makedirs(sys.argv[1], exist_ok=True)
names = []
for i in range(12):
	w, h = 320 + 16 * i, 240
	p = Image.new("RGB", (w, h))
	for x, y, c in ((0, 0, (255, 0, 0)), (1, 0, (0, 255, 0)), (0, 1, (0, 0, 255)), (1, 1, (255, 255, 0))):		# Red, green; blue, yellow.
		p.paste(c, (x * w // 2, y * h // 2, (x + 1) * w // 2, (y + 1) * h // 2))
	b = io.BytesIO()
	p.save(b, "JPEG", quality=95)
	jpeg = b.getvalue()
	name = hashlib.sha1(jpeg).hexdigest() + ".osm"
	with open(os.path.join(sys.argv[1], name), "wb") as f:
		f.write(b"OSMEDIA1" + struct.pack("<4I", w, h, 1, 0) + struct.pack("<3I", 24 + 12, len(jpeg), 0) + jpeg)
	names.append(name)
open(os.path.join(sys.argv[1], "list"), "w").write("\n".join(names) + "\n")
