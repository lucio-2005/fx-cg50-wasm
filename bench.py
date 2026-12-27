# Compare the speed of Python and WebAssembly. Takes about a minute.
# Copy this file, bench.wasm and wasm.mpy to the calculator, then open this one.
from time import time
import wasm

def nop(x):
    return x

def fib(n):
    return n if n < 2 else fib(n - 1) + fib(n - 2)

def sieve(n):
    mem = bytearray(n)
    count = 0
    for i in range(2, n):
        if not mem[i]:
            count += 1
            for j in range(i * 2, n, i):
                mem[j] = 1
    return count

def crc(n):
    c = 0xffffffff
    for i in range(n):
        c ^= i & 0xff
        for k in range(8):
            c = (c >> 1) ^ 0xedb88320 if c & 1 else c >> 1
    c ^= 0xffffffff
    return c - (1 << 32) if c >> 31 else c

def mandel(n):
    total = 0
    for j in range(n):
        for i in range(n):
            a = i * 12288 // n - 8192
            b = j * 8192 // n - 4096
            x = y = k = 0
            while k < 30:
                x2 = (x * x) >> 12
                y2 = (y * y) >> 12
                if x2 + y2 > 16384:
                    break
                y = ((x * y) >> 11) + b
                x = x2 - y2 + a
                k += 1
            total += k
    return total

def floats(n):
    x = 0.5
    for i in range(n):
        x = 3.7 * x * (1.0 - x)
    return x

# Time of one f(*args) call in ms. The clock only has 128 ticks per second, so
# repeat until it takes at least 1.5 s.
def measure(f, *args):
    n = 1
    while True:
        t = time()
        for _ in range(n):
            f(*args)
        t = time() - t
        if t >= 1.5:
            return t * 1000 / n
        n = n * 2 if t < 0.2 else int(n * 1.8 / t) + 1

with open("bench.wasm", "rb") as f:
    m = wasm.Instance(f.read())

print("Test     Python ms  Wasm ms  Ratio")
for f, name, arg in (
    (fib, "fib", 15), (sieve, "sieve", 2000), (crc, "crc", 256),
    (mandel, "mandel", 16), (floats, "floats", 500), (nop, "nop", 1)):
    if f(arg) != m.call(name, arg):
        print(name, "RESULTS DIFFER")
    p = measure(f, arg)
    w = measure(m.call, name, arg)
    print("%-8s %9.3f %8.3f %5.1fx" % (name, p, w, p / w))
print("Done")
