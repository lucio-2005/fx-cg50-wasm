# Tests for the wasm module. Prints "all passed".
# Copy this file, test.wasm and wasm.mpy to the calculator, then open this one.
import gc
import wasm

def check(name, value, expected):
    assert value == expected, (name, value, expected)

def raises(exception, function, *args):
    try:
        function(*args)
    except exception:
        return
    raise AssertionError("no " + exception.__name__)

def add(a, b):
    return a + b

def ignore(*args):
    pass

def recurse(n):
    return m.call("recurse", n - 1) if n > 0 else 0

def load(add=add, log=ignore, recurse=recurse, **options):
    return wasm.Instance(code, {"env": {"add": add, "log": log,
        "recurse": recurse}}, **options)

with open("test.wasm", "rb") as f:
    code = f.read()

# Arguments and return values
logs = []
m = load(log=lambda *args: logs.append(args))
check("add", m.call("add", 2, -5), -3)
check("wrap", m.call("add", 0x7fffffff, 1), -0x80000000)
check("unsigned", m.call("add", 0xffffffff, 0), -1)
check("add64", m.call("add64", 0x123456789abcdef0, -1), 0x123456789abcdeef)
check("negative", m.call("add64", -0x8000000000000000, 5), -0x7ffffffffffffffb)
check("square", m.call("square", 1.5), 2.25)
check("mixed", m.call("mixed", 1, 2 ** 33, 0.5, -3.25), 8589934588.75)

# Calls
check("fib", m.call("fib", 15), 610)
check("callback", m.call("callback", 41), 84)
check("log", logs, [(-5000000000, 1.5, 0.25)])
check("recurse", m.call("recurse", 4), 30)
check("inc", m.call("indirect", 0, 5), 6)
check("twice", m.call("indirect", 1, 5), 10)

# Memory
buffer = m.call("get_buffer")
m.call("fill")
check("fill", m.read(buffer, 15), b"\x01\x44\x33\x22\x11\x66\x55\x08\x07\x06\x05\x04\x03\x02\x01")
m.write(buffer, b"123456789")
check("crc", m.call("crc", 9) & 0xffffffff, 0xcbf43926)
check("sieve", m.call("sieve", 20000), 2262)
size = m.memsize()
m.call("grow", 1)
check("grow", m.memsize(), size + 65536)
check("new page", m.read(size, 8), bytes(8))
check("old page", m.read(buffer, 9), b"123456789")

# Errors
def bad_add(a, b):
    raise KeyError("from Python")

raises(RuntimeError, m.call, "divide", 1, 0)
raises(RuntimeError, m.call, "bad_address")
raises(RuntimeError, m.call, "overflow", 0)
check("after errors", m.call("add", 2, 3), 5)
raises(AttributeError, m.call, "missing")
raises(TypeError, m.call, "add", 1)
raises(TypeError, m.call, "add", 1, "a")
raises(IndexError, m.read, m.memsize() - 1, 2)
raises(IndexError, m.read, -1, 1)
raises(ImportError, wasm.Instance, code)
raises(RuntimeError, wasm.Instance, code[:200])
raises(KeyError, load(add=bad_add).call, "callback", 1)
raises(TypeError, load(add=lambda a, b: "x").call, "callback", 1)

# Memory management: programs are kept while they're used and freed afterwards
def collecting_add(a, b):
    gc.collect()
    junk = [bytearray(500) for i in range(20)]
    return a + b

gc.collect()
free = gc.mem_free()
for i in range(40):
    other = load()
    gc.collect()
    check("other", other.call("fib", 5), 5)
other = None
gc.collect()
assert free - gc.mem_free() < 2000, "memory leak"
check("still loaded", m.call("fib", 12), 144)
check("collect in callback", load(add=collecting_add).call("callback", 3), 8)

# Using too much stack has to end in an exception
m = load(recurse=lambda n: m.call("recurse", n + 1))
raises(RuntimeError, m.call, "recurse", 0)
m = load(stack=60000)
raises(RuntimeError, m.call, "overflow", 0)

print("all passed")
