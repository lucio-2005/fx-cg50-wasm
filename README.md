# WebAssembly for PythonExtra+

Run WebAssembly programs, for instance compiled from C or Rust, from Python on the CASIO fx-CG 50 (Graph 90+E). It's a module based on the [wasm3](https://github.com/wasm3/wasm3) interpreter.

![A Mandelbrot set drawn by the example](.github/example.png)

It works with [PythonExtra+](https://github.com/lucio-2005/PythonExtra-Plus) 1.0.0 or later, but not with the original PythonExtra or CASIO's own Python app.

## Installing

1. Back up your calculator, as a bug in a C module can crash it.
2. Download `wasm.mpy` from the [latest release](../../releases/latest), or [build it](#building).
3. Copy it to the calculator by USB.

The release also has `examples.zip`, with these files and the licences. Copy the ones that you want to the calculator, next to `wasm.mpy`:

| Files | |
|-|-|
| `example.py`, `example.wasm` | Draws a Mandelbrot set |
| `bench.py`, `bench.wasm` | Compares the speed of Python and WebAssembly |
| `test.py`, `test.wasm` | Tests, which print "all passed" |

## Using it

```python
import wasm

with open("program.wasm", "rb") as f:
    m = wasm.Instance(f.read(), {"env": {"log": print}})
print(m.call("add", 1, 2))
```

| Function | |
|-|-|
| `wasm.Instance(code, imports=None, stack=4096)` | Loads a program. `imports` has the Python functions that it can call, as `{module: {name: function}}`. `stack` is the size of its stack in bytes |
| `m.call(name, *args)` | Calls an exported function |
| `m.read(address, size)` | Copies data from the program's memory |
| `m.write(address, data)` | Copies data to the program's memory |
| `m.memsize()` | Size of the program's memory in bytes |

- Integers wrap around like in C, and 32-bit results are signed.
- If the program crashes, `call()` raises `RuntimeError`. Exceptions raised by imported functions come out of `call()`. AC/ON raises `KeyboardInterrupt`.
- Calling an imported Python function is slow, so do as much as possible in each call.
- WebAssembly is little-endian but the calculator is big-endian. Use `"<"` with the `struct` module, and swap the bytes of pixels meant for gint images.
- The module takes about 150 kB of memory.

## Compiling programs

With Clang and LLD:

```bash
clang --target=wasm32 -O2 -mbulk-memory -nostdlib -Wl,--no-entry \
    -Wl,-z,stack-size=4096 -o program.wasm program.c
```

Export functions with `__attribute__((export_name("name")))` and declare imports with `__attribute__((import_module("env"), import_name("name")))`. There is no libc and no WASI. The programs above are in [`programs`](programs).

Memory comes in pages of 64 kB, up to about 2.8 MB in total. The default stack size would take a whole page, so the command above reduces it.

## Building

With [Docker](https://docs.docker.com/get-started/get-docker/) installed, on Linux or macOS:

```bash
./build.sh
```

If you have the [fxSDK](https://git.planet-casio.com/Lephenixnoir/fxsdk) and the Python packages `pyelftools` and `ar`, run `make` instead.

GitHub Actions also builds every push to `main` and every pull request. The files are at the bottom of the run's page, in the **Actions** tab. When a release is published, `wasm.mpy` and `examples.zip` are attached to it.

| File | |
|-|-|
| [`module.c`](module.c) | The Python module |
| [`src/wasm3`](src/wasm3) | wasm3's interpreter |
| [`src/wasm3_port.h`](src/wasm3_port.h) | wasm3's configuration |
| [`src/libc.c`](src/libc.c) | The C functions that wasm3 needs |
| [`Makefile`](Makefile) | Source files and the PythonExtra+ version |
| [`AGENTS.md`](AGENTS.md) | Instructions for AI tools |

This was made from the [module template](https://github.com/lucio-2005/PythonExtra-Plus-Module).

## Licence

[MIT](LICENSE). The licences of wasm3 and the other code in `wasm.mpy` are in [`THIRD-PARTY.md`](THIRD-PARTY.md).
