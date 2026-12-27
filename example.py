# Copy this file, example.wasm and wasm.mpy to the calculator, then open this one.
from gint import *
import wasm

W, ROWS = 396, 16
with open("example.wasm", "rb") as f:
    m = wasm.Instance(f.read())

dclear(C_WHITE)
for y in range(0, 224, ROWS):
    ptr = m.call("render", y, -2600, 0, 38, 40)
    dimage(0, y, image_rgb565(W, ROWS, m.read(ptr, W * ROWS * 2)))
    dupdate()

getkey()
